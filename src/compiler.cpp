#include "frontend.hpp"
#include "dependencies.hpp"
#include "support.hpp"
#include "linker.hpp"
#include <llvm/Config/llvm-config.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/TargetParser/Host.h>

namespace e {
namespace {
std::string targetTriple(const MacroTarget &platform) {
    if (platform.name() == MacroTarget::host().name())
        return llvm::sys::getDefaultTargetTriple();
    auto cpu = platform.cpu;
    if (cpu == "x86")
        cpu = "i686";
    if (cpu == "arm64")
        cpu = "aarch64";
    if (cpu == "arm")
        cpu = platform.system == "Windows" ? "thumbv7" : "armv7";
    if (platform.system == "Windows")
        return (cpu + "-pc-windows-msvc").toStdString();
    if (platform.system == "Linux")
        return (cpu + "-unknown-linux-" + (platform.cpu == "arm" ? "gnueabihf" : "gnu")).toStdString();
    require(platform.system == "macOS" && platform.bits() == 64, "不支持的 LLVM 目标 " + platform.name());
    return (cpu + "-apple-macosx11.0.0").toStdString();
}

std::unique_ptr<llvm::TargetMachine> createMachine(const MacroTarget &platform) {
    using namespace llvm;
    static const bool initialized = [] {
    // Register only the backends linked into this build. Static LLVM
    // distributions need not contain all of LLVM's optional targets.
#ifdef ECC_LLVM_X86
        LLVMInitializeX86TargetInfo();
        LLVMInitializeX86Target();
        LLVMInitializeX86TargetMC();
        LLVMInitializeX86AsmPrinter();
#endif
#ifdef ECC_LLVM_AArch64
        LLVMInitializeAArch64TargetInfo();
        LLVMInitializeAArch64Target();
        LLVMInitializeAArch64TargetMC();
        LLVMInitializeAArch64AsmPrinter();
#endif
#ifdef ECC_LLVM_ARM
        LLVMInitializeARMTargetInfo();
        LLVMInitializeARMTarget();
        LLVMInitializeARMTargetMC();
        LLVMInitializeARMAsmPrinter();
#endif
        return !InitializeNativeTarget() && !InitializeNativeTargetAsmPrinter();
    }();
    require(initialized, "LLVM 无法初始化本机目标");
#if LLVM_VERSION_MAJOR >= 21
    auto triple = Triple(targetTriple(platform));
#else
    auto triple = targetTriple(platform);
#endif
    std::string diagnostic;
    auto target = TargetRegistry::lookupTarget(triple, diagnostic);
    require(target, Str::fromStdString(diagnostic));
    std::unique_ptr<TargetMachine> machine(
        target->createTargetMachine(triple, "generic", "", TargetOptions(), Reloc::PIC_));
    require(bool(machine), "无法创建 LLVM 目标机");
    return machine;
}

Bytes emitModule(llvm::Module &module, llvm::TargetMachine &machine, Output kind) {
    using namespace llvm;
    std::string diagnostic;
    raw_string_ostream log(diagnostic);
    if (verifyModule(module, &log))
        fail("LLVM 校验失败\n" + Str::fromStdString(diagnostic));
    if (kind == Output::Check || kind == Output::CheckMethods)
        return {};
    SmallVector<char, 0> data;
    raw_svector_ostream output(data);
    if (kind == Output::IR)
        module.print(output, nullptr);
    else {
        llvm::legacy::PassManager passes;
        require(!machine.addPassesToEmitFile(passes, output, nullptr, CodeGenFileType::ObjectFile),
                "目标机不能生成对象文件");
        passes.run(module);
    }
    return {data.data(), int(data.size())};
}

Bytes compileProject(const Project &project, Output kind, bool debug, const MacroTarget &platform,
                     QStringList *supports, const CompileNotice &notice) {
    const auto machine = createMachine(platform);
    auto active = preprocess(project, platform);
    auto deps = Dependencies::inspectTarget(active, platform);
    if (notice) {
        // The root has already been expanded. Imported modules are counted
        // in the resolver, before their platform-specific branches disappear.
        deps.x86Blocks += legacyX86Blocks(project);
        if (deps.x86Blocks)
            notice(deps.architectureNotice());
    }
    auto linked = deps.link(active, platform.name());
    if (supports)
        *supports = deps.supportProjects(active, true);
    ir::Generator gen(linked, platform);
    gen.debug = debug;
    for (const auto &d : deps.items)
        if (d.kind == DependencyKind::Library)
            gen.addLibrary(d.library);
#if LLVM_VERSION_MAJOR >= 21
    gen.module.setTargetTriple(machine->getTargetTriple());
#else
    gen.module.setTargetTriple(machine->getTargetTriple().str());
#endif
    gen.module.setDataLayout(machine->createDataLayout());
    require(gen.module.getDataLayout().getPointerSizeInBits() == unsigned(platform.bits()),
            "LLVM 指针大小与目标不符 " + platform.name());
    gen.generate(kind);
    return emitModule(gen.module, *machine, kind);
}
} // namespace

Bytes compile(const Project &project, Output kind, bool debug, const MacroTarget &target,
              const CompileNotice &notice) {
    return compileProject(project, kind, debug, target, nullptr, notice);
}

void build(const Project &project, const Str &output, bool debug, const MacroTarget &target,
           const CompileNotice &notice) {
    require(!isSupport(project), "支持库请生成对象文件，不能直接运行");
    QTemporaryDir d;
    require(d.isValid(), "无法创建临时链接目录");
    auto obj = d.filePath("program.obj");
    QStringList supports;
    saveFile(obj, compileProject(project, Output::ProgramObject, debug, target, &supports, notice));
    QStringList objects{obj};
    for (const auto &file : supports) {
        auto object = d.filePath("support-" + Str::number(objects.size()) + ".obj");
        saveFile(object, compile(Project::read(file), Output::Object, false, target));
        objects << object;
    }
    linkProgram(std::move(objects), output, debug, target);
}
} // namespace e
