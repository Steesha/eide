#include "../rt.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <csignal>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#include <wchar.h>
#endif

using namespace e::rt;
namespace {
bool validColor(i32 n) {
    return n >= 1 && n <= 16;
}
bool writeBytes(const QByteArray &bytes) {
    return std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout) == size_t(bytes.size()) &&
           !std::fflush(stdout);
}

// Disable line editing and echo only for the duration of a console read.
// Pipes keep the same stdio stream as 标准输入 so buffered bytes aren't lost.
struct InputMode {
    bool active = false;
#ifdef Q_OS_WIN
    HANDLE handle = GetStdHandle(STD_INPUT_HANDLE);
    DWORD initial = 0;
    bool interactive = GetConsoleMode(handle, &initial);
    bool begin() {
        if (!interactive)
            return true;
        if (!GetConsoleMode(handle, &initial))
            return false;
        active = SetConsoleMode(
            handle, initial & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT | ENABLE_PROCESSED_INPUT));
        return active;
    }
    void reset() {
        if (active)
            SetConsoleMode(handle, initial);
        active = false;
    }
#else
    termios initial{};
    bool interactive = isatty(STDIN_FILENO);
    bool begin() {
        if (!interactive)
            return true;
        if (tcgetattr(STDIN_FILENO, &initial))
            return false;
        auto mode = initial;
        mode.c_lflag &= ~(ICANON | ECHO | ECHONL | ISIG);
        mode.c_cc[VMIN] = 1;
        mode.c_cc[VTIME] = 0;
        active = tcsetattr(STDIN_FILENO, TCSANOW, &mode) == 0;
        return active;
    }
    void reset() {
        if (!active)
            return;
        while (tcsetattr(STDIN_FILENO, TCSANOW, &initial) && errno == EINTR) {
        }
#ifdef PENDIN
        // BSD marks pending input for reprocessing on the transition back
        // to canonical mode. Let the driver finish it without flushing keys.
        int available = 0;
        if (!(initial.c_lflag & PENDIN))
            ioctl(STDIN_FILENO, FIONREAD, &available);
#endif
        active = false;
    }
#endif
    ~InputMode() { reset(); }
};
struct ReadScope {
    InputMode &mode;
    ~ReadScope() { mode.reset(); }
};

#ifdef Q_OS_WIN
WORD consoleColor(i32 value) {
    // SDK colour indices use RGB order, Win32 attributes use BGR.
    int n = value - 1;
    return WORD(((n & 1) << 2) | (n & 2) | ((n & 4) >> 2) | (n & 8));
}
#else
QByteArray moveTo(int x, int y) {
    return "\033[" + QByteArray::number(y + 1) + ";" + QByteArray::number(x + 1) + "H";
}
QByteArray colors(int fg, int bg) {
    auto ansiCode = [](int n, int base) {
        return QByteArray::number(base + ((n - 1) & 7) + (n > 8 ? 60 : 0));
    };
    return "\033[" + ansiCode(fg, 30) + ";" + ansiCode(bg, 40) + "m";
}
int columns(uint scalar) {
    auto count = ::wcwidth(wchar_t(scalar));
    if (count >= 0)
        return count;
    // The runtime can start in the C locale. Do not change the process
    // locale just to calculate widths for Chinese terminal cells.
    if (QChar::isMark(scalar))
        return 0;
    return (scalar >= 0x1100 &&
            (scalar <= 0x115f || (scalar >= 0x2e80 && scalar <= 0xa4cf) ||
             (scalar >= 0xac00 && scalar <= 0xd7a3) || (scalar >= 0xf900 && scalar <= 0xfaff) ||
             (scalar >= 0xff01 && scalar <= 0xff60) || scalar >= 0x1f300))
               ? 2
               : 1;
}
struct Cell {
    QString glyph = " ";
    int foreground = 8, background = 1;
};
#endif

struct Terminal {
    InputMode input;
    bool afterCR = false;
#ifdef Q_OS_WIN
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD status = 0;
    bool interactive = GetConsoleMode(output, &status);
    CONSOLE_CURSOR_INFO original{};
    bool changed = false;
    QSize size() const {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (!interactive || !GetConsoleScreenBufferInfo(output, &info))
            return {0, 0};
        return {info.dwSize.X, info.dwSize.Y};
    }
    bool cursor(QPoint &point) {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (!interactive || !GetConsoleScreenBufferInfo(output, &info))
            return false;
        point = {info.dwCursorPosition.X, info.dwCursorPosition.Y};
        return true;
    }
    bool move(QPoint point) {
        return valid(point) && SetConsoleCursorPosition(output, {SHORT(point.x()), SHORT(point.y())});
    }
    bool visible(bool show) {
        CONSOLE_CURSOR_INFO info{};
        if (!interactive || !GetConsoleCursorInfo(output, &info))
            return false;
        if (!changed)
            original = info;
        info.bVisible = show;
        if (!SetConsoleCursorInfo(output, &info))
            return false;
        changed = true;
        return true;
    }
    void restore() {
        input.reset();
        if (changed)
            SetConsoleCursorInfo(output, &original);
        changed = false;
    }
    void clear() {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        if (!interactive || !GetConsoleScreenBufferInfo(output, &info))
            return;
        DWORD total = DWORD(info.dwSize.X) * DWORD(info.dwSize.Y), n = 0;
        FillConsoleOutputCharacterW(output, L' ', total, {0, 0}, &n);
        FillConsoleOutputAttribute(output, info.wAttributes, total, {0, 0}, &n);
        SetConsoleCursorPosition(output, {0, 0});
    }
    bool write(const QString &s, int fg = 0, int bg = 0) {
        if (!interactive)
            return writeBytes(s.toUtf8());
        CONSOLE_SCREEN_BUFFER_INFO before{};
        if (fg && (!GetConsoleScreenBufferInfo(output, &before) ||
                   !SetConsoleTextAttribute(output, consoleColor(fg) | (consoleColor(bg) << 4))))
            return false;
        int offset = 0;
        while (offset < s.size()) {
            DWORD n = 0;
            if (!WriteConsoleW(output, s.utf16() + offset, DWORD(qMin(16384, s.size() - offset)), &n,
                               nullptr) ||
                !n)
                break;
            offset += int(n);
        }
        if (fg)
            SetConsoleTextAttribute(output, before.wAttributes);
        return offset == s.size();
    }
    int fill(QPoint at, int count, const QString &glyph, int bg) {
        COORD start{SHORT(at.x()), SHORT(at.y())};
        DWORD n = 0;
        if (!bg) {
            if (glyph.at(0).isSurrogate())
                return -1;
            return FillConsoleOutputCharacterW(output, glyph.at(0).unicode(), DWORD(count), start, &n)
                       ? int(n)
                       : -1;
        }
        // Preserve the foreground and all non-colour attributes.
        std::array<WORD, 512> attrs{};
        int done = 0, cols = size().width();
        while (done < count && cols > 0) {
            DWORD chunk = DWORD(qMin(int(attrs.size()), count - done));
            if (!ReadConsoleOutputAttribute(output, attrs.data(), chunk, start, &n) || !n)
                break;
            for (DWORD i = 0; i < n; ++i)
                attrs[i] = WORD((attrs[i] & ~0xf0) | (consoleColor(bg) << 4));
            if (!WriteConsoleOutputAttribute(output, attrs.data(), n, start, &n) || !n)
                break;
            done += int(n);
            auto next = start.X + int(n);
            start = {SHORT(next % cols), SHORT(start.Y + next / cols)};
        }
        return done || !count ? done : -1;
    }
#else
    bool interactive = isatty(STDOUT_FILENO) && qgetenv("TERM") != "dumb";
    bool hidden = false, known = false;
    QPoint point;
    QByteArray pending;
    // VT has no portable read-screen operation. Keep the glyphs and colours
    // written through this console so a background fill can redraw them.
    QHash<quint64, Cell> cells;
    static quint64 key(int x, int y) { return quint64(y) << 32 | quint32(x); }
    QSize size() const {
        if (!interactive)
            return {0, 0};
        winsize ws{};
        if (!ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) && ws.ws_col && ws.ws_row)
            return {ws.ws_col, ws.ws_row};
        return {80, 24};
    }
    bool cursor(QPoint &result) {
        if (!interactive)
            return false;
        if (!known && !query())
            return false;
        result = point;
        return true;
    }
    bool query() {
        // Query only a matching interactive terminal. Never read a pipe or
        // wait indefinitely for a terminal that doesn't report its cursor.
        struct stat in{}, out{};
        pollfd fd{STDIN_FILENO, POLLIN, 0};
        if (!input.interactive || input.active || !pending.isEmpty() || fstat(STDIN_FILENO, &in) ||
            fstat(STDOUT_FILENO, &out) || in.st_rdev != out.st_rdev || poll(&fd, 1, 0) != 0 ||
            !input.begin())
            return false;
        ReadScope guard{input};
        if (!writeBytes("\033[6n"))
            return false;
        QElapsedTimer timer;
        timer.start();
        while (pending.size() < 32) {
            auto wait = 80 - int(timer.elapsed());
            char c;
            if (wait <= 0 || poll(&fd, 1, wait) <= 0 || ::read(STDIN_FILENO, &c, 1) != 1)
                break;
            pending += c;
            if (c == 'R') {
                auto prefix = pending.lastIndexOf("\033[");
                if (prefix < 0)
                    continue;
                const auto parts = pending.mid(prefix + 2, pending.size() - prefix - 3).split(';');
                if (parts.size() != 2)
                    continue;
                auto row = parts[0].toInt(), col = parts[1].toInt();
                if (row <= 0 || col <= 0 || !valid({col - 1, row - 1}))
                    continue;
                pending.truncate(prefix);
                point = {col - 1, row - 1};
                known = true;
                return true;
            }
        }
        return false;
    }
    bool move(QPoint p) {
        if (!valid(p) || !writeBytes(moveTo(p.x(), p.y())))
            return false;
        point = p;
        known = true;
        return true;
    }
    bool visible(bool show) {
        if (!interactive || !writeBytes(show ? "\033[?25h" : "\033[?25l"))
            return false;
        hidden = !show;
        return true;
    }
    void restore() {
        input.reset();
        if (hidden)
            visible(true);
    }
    void clear() {
        if (interactive && writeBytes("\033[2J\033[H")) {
            known = true;
            point = {0, 0};
            cells.clear();
        }
    }
    void track(const QString &s, int fg, int bg) {
        if (!known)
            return;
        auto screen = size();
        int &x = point.rx(), &y = point.ry();
        auto nextLine = [&] {
            x = 0;
            if (y + 1 < screen.height())
                ++y;
            else
                cells.clear();
        };
        for (auto c : s.toUcs4()) {
            if (c == '\r') {
                x = 0;
                continue;
            }
            if (c == '\n') {
                nextLine();
                continue;
            }
            if (c == '\t') {
                x = qMin((x / 8 + 1) * 8, screen.width() - 1);
                continue;
            }
            if (c == '\b') {
                x = qMax(0, x - 1);
                continue;
            }
            if (c == '\033') {
                known = false;
                cells.clear();
                break;
            }
            if (c < 32 || c == 127)
                continue;
            auto width = columns(c);
            if (width == 0)
                continue;
            if (x + width > screen.width())
                nextLine();
            cells[key(x, y)] = {QString::fromUcs4(&c, 1), fg, bg};
            if (width == 2)
                cells[key(x + 1, y)] = {QString(), fg, bg};
            x += width;
        }
        x = qMin(x, screen.width() - 1);
    }
    bool write(const QString &s, int fg = 0, int bg = 0) {
        if (!interactive)
            return writeBytes(s.toUtf8());
        auto content = s.toUtf8();
        if (fg)
            content = colors(fg, bg) + content + "\033[0m";
        if (!writeBytes(content))
            return false;
        track(s, fg ? fg : 8, bg ? bg : 1);
        return true;
    }
    int fill(QPoint at, int count, const QString &glyph, int bg) {
        const auto screen = size();
        const auto width = bg ? 1 : qMax(1, columns(glyph.toUcs4().first()));
        int x = at.x(), y = at.y(), done = 0;
        if (!writeBytes("\0337"))
            return -1;
        while (done < count && y < screen.height()) {
            auto row = moveTo(x, y);
            int lastFg = 0, lastBg = 0;
            while (done < count && x + width <= screen.width()) {
                auto &cell = cells[key(x, y)];
                if (bg)
                    cell.background = bg;
                else
                    cell.glyph = glyph;
                if (lastFg != cell.foreground || lastBg != cell.background) {
                    lastFg = cell.foreground;
                    lastBg = cell.background;
                    row += colors(lastFg, lastBg);
                }
                row += cell.glyph.toUtf8();
                if (width == 2)
                    cells[key(x + 1, y)] = {QString(), lastFg, lastBg};
                ++done;
                x += width;
            }
            if (!writeBytes(row)) {
                done = -1;
                break;
            }
            x = 0;
            ++y;
        }
        return writeBytes("\033[0m\0338") ? done : -1;
    }
#endif
    bool valid(QPoint p) const {
        auto screen = size();
        return p.x() >= 0 && p.y() >= 0 && p.x() < screen.width() && p.y() < screen.height();
    }
    int readByte() {
#ifndef Q_OS_WIN
        if (!pending.isEmpty()) {
            auto c = uchar(pending.at(0));
            pending.remove(0, 1);
            return c;
        }
#endif
        return std::getc(stdin);
    }
    QString readCharacter() {
#ifdef Q_OS_WIN
        if (input.active) {
            wchar_t units[2];
            DWORD n = 0;
            if (!ReadConsoleW(input.handle, units, 1, &n, nullptr) || !n)
                return {};
            if (QChar::isHighSurrogate(units[0]) && ReadConsoleW(input.handle, units + 1, 1, &n, nullptr) &&
                n)
                return QString::fromWCharArray(units, 2);
            return QString::fromWCharArray(units, 1);
        }
#endif
        int first = readByte();
        if (afterCR && first == '\n')
            first = readByte();
        afterCR = first == '\r' && !input.interactive;
        if (first == EOF)
            return {};
        if (first < 128)
            return QString(QChar(first));
        int length = first < 0xc2 ? 1 : first < 0xe0 ? 2 : first < 0xf0 ? 3 : first < 0xf5 ? 4 : 1;
        char buffer[4] = {char(first)};
        int i = 1;
        for (; i < length; ++i) {
            int c = readByte();
            if (c == EOF)
                break;
            if ((c & 0xc0) != 0x80) {
                std::ungetc(c, stdin);
                break;
            }
            buffer[i] = char(c);
        }
        return QString::fromUtf8(buffer, i);
    }
    bool interrupted(int code) {
        if (!input.active || code >= 128)
            return false;
        int signal = 0;
#ifdef Q_OS_WIN
        if ((input.initial & ENABLE_PROCESSED_INPUT) && code == 3)
            signal = SIGINT;
#else
        if (code == input.initial.c_cc[VEOF])
            return true;
        if (input.initial.c_lflag & ISIG) {
            if (code == input.initial.c_cc[VINTR])
                signal = SIGINT;
            else if (code == input.initial.c_cc[VQUIT])
                signal = SIGQUIT;
            else if (code == input.initial.c_cc[VSUSP])
                signal = SIGTSTP;
        }
#endif
        if (!signal)
            return false;
        // Deliver the terminal's usual signal only after restoring echo,
        // canonical input and cursor visibility.
        restore();
        std::raise(signal);
        return true;
    }
    ~Terminal() { restore(); }
};

// All console objects address the same process streams. Dropping a clone
// must not restore the cursor while another object is still using it.
std::weak_ptr<Terminal> active;
struct Console : NativeObject {
    std::shared_ptr<Terminal> device = active.lock();
    Console() {
        if (!device) {
            device = std::make_shared<Terminal>();
            active = device;
            restoreConsole = [] {
                if (auto terminal = active.lock())
                    terminal->restore();
            };
        }
    }
    Console *clone() const override { return new Console(*this); }
};
struct CursorScope {
    Terminal &device;
    QPoint before;
    bool saved = false;
#ifndef Q_OS_WIN
    bool known = false;
#endif
    explicit CursorScope(Terminal &terminal) : device(terminal) {}
    bool start(int x, int y, bool position, bool save) {
        if (!device.interactive)
            return true;
        if (save) {
#ifdef Q_OS_WIN
            if (!device.cursor(before))
                return false;
#else
            if (!writeBytes("\0337"))
                return false;
            before = device.point;
            known = device.known;
#endif
            saved = true;
        }
        return !position || device.move({x, y});
    }
    ~CursorScope() {
        if (!saved)
            return;
#ifdef Q_OS_WIN
        device.move(before);
#else
        device.point = before;
        device.known = writeBytes("\0338") && known;
#endif
    }
};
int fill(Terminal &device, QPoint at, int count, const QString &glyph, int bg) {
    if (count < 0 || !device.valid(at))
        return -1;
    auto size = device.size();
    auto remaining = i64(size.height() - at.y()) * size.width() - at.x();
    return device.fill(at, int(qMin<i64>(count, remaining)), glyph, bg);
}
} // namespace

extern "C" {
Object *e_terminal_new() {
    return new Console;
}
void e_terminal_clear(Console *c) {
    c->device->clear();
}
Object *e_terminal_input(Console *c, i32 x, i32 y, i32 position, i32 save, i32 echo, Object *mask,
                         i32 hasMask, i32 line, i32 limit) {
    auto &device = *c->device;
    CursorScope cursor(device);
    if ((line && limit <= 0) || !cursor.start(x, y, position, save) || !device.input.begin())
        return text("");
    ReadScope guard{device.input};
    bool reflect = echo && device.input.interactive && device.interactive;
    auto replacement = str(mask);
    QString result;
    do {
        auto glyph = device.readCharacter();
        if (glyph.isEmpty() || device.interrupted(glyph.at(0).unicode()))
            break;
        if (line && (glyph == "\n" || glyph == "\r")) {
#ifdef Q_OS_WIN
            if (reflect)
                device.write("\r\n");
#else
            if (reflect)
                device.write("\n");
#endif
            break;
        }
        if (line) {
            limit -= ansi(glyph).size();
            if (limit < 0)
                break;
        }
        result += glyph;
        if (reflect)
            device.write(hasMask ? replacement : glyph);
    } while (line && limit > 0);
    return text(result);
}
i32 e_terminal_output(Console *c, i32 x, i32 y, i32 position, i32 save, i32 fg, i32 bg, Object *data) {
    if (!validColor(fg) || !validColor(bg))
        return 0;
    CursorScope cursor(*c->device);
    return cursor.start(x, y, position, save) && c->device->write(str(data), fg, bg);
}
i32 e_terminal_move(Console *c, i32 x, i32 y) {
    return c->device->move({x, y});
}
i32 e_terminal_cursor(Console *c, i32 *x, i32 *y) {
    QPoint pos;
    if (!c->device->cursor(pos))
        return 0;
    *x = pos.x();
    *y = pos.y();
    return 1;
}
void e_terminal_size(Console *c, i32 *width, i32 *height) {
    auto size = c->device->size();
    *width = size.width();
    *height = size.height();
}
i32 e_terminal_visible(Console *c, i32 show) {
    return c->device->visible(show != 0);
}
i32 e_terminal_background(Console *c, i32 x, i32 y, i32 bg, i32 count) {
    return validColor(bg) ? fill(*c->device, {x, y}, count, {}, bg) : -1;
}
i32 e_terminal_fill(Console *c, i32 x, i32 y, Object *pattern, i32 count) {
    auto s = str(pattern);
    if (s.isEmpty())
        return -1;
    return fill(*c->device, {x, y}, count, s.left(s.at(0).isHighSurrogate() ? 2 : 1), 0);
}
} // extern "C"
