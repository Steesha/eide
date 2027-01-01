#include "extensions.hpp"
#include "script.hpp"
#include "datasource.hpp"
#include "endpoints.hpp"
#include "oa.hpp"
#include "extmenu.hpp"
#include "../platform/capture.hpp"
#include "film.hpp"
#include "jedi.hpp"
#include "vclbase.hpp"
#include "accordion.hpp"
#include "advancedtabs.hpp"
#include "iext2extras.hpp"
#include "richedit.hpp"
#include "htmlview.hpp"
#include "vectorframe.hpp"
#include "grid.hpp"
#include "figures.hpp"
#include "codeedit.hpp"
#include "iext5.hpp"
#include "iext6.hpp"
#include "logo.hpp"
#include "chart.hpp"
#include <iterator>
#include <limits>

namespace e::rt {
namespace {
const Extension implementations[]{
    {makeScript, readScript, writeScript, bindScript, scriptCommand},
    {makeEndpoints, readEndpoints, writeEndpoints, bindEndpoints, endpointsCommand},
    {makeDataSource, readDataSource, writeDataSource, bindDataSource, dataSourceCommand},
    {makeOA, readOA, writeOA, bindOA, oaCommand},
    {makeCapture, readCapture, writeCapture, bindCapture, captureCommand},
    {makeExtMenu, readExtMenu, writeExtMenu, bindExtMenu, extmenuCommand, readExtMenuBytes,
     writeExtMenuBytes},
    {makeFilm, readFilm, writeFilm, bindFilm, filmCommand},
    {makeJedi, readJedi, writeJedi, bindJedi, jediCommand, jediBytes, writeJediBytes},
    {makeVclBase, readVclBase, writeVclBase, bindVclBase, vclbaseCommand, vclbaseBytes, writeVclBaseBytes},
    {makeAccordion, readAccordion, writeAccordion, bindAccordion, accordionCommand, readAccordionBytes,
     writeAccordionBytes},
    {makeAdvancedTabs, readAdvancedTabs, writeAdvancedTabs, bindAdvancedTabs, advancedTabsCommand,
     readAdvancedTabsBytes, writeAdvancedTabsBytes},
    {makeIext2Extras, readIext2Extras, writeIext2Extras, bindIext2Extras, iext2ExtrasCommand,
     readIext2ExtrasBytes, writeIext2ExtrasBytes},
    {makeRichEdit, readRichEdit, writeRichEdit, bindRichEdit, richEditCommand},
    {makeHtmlView, readHtmlView, writeHtmlView, bindHtmlView, htmlviewCommand},
    {makeVectorFrame, readVectorFrame, writeVectorFrame, bindVectorFrame, vectorframeCommand},
    {makeCodeEdit, readCodeEdit, writeCodeEdit, bindCodeEdit, codeeditCommand},
    {makeFigures, readFigures, writeFigures, bindFigures, figuresCommand, readFiguresBytes,
     writeFiguresBytes},
    {makeIext5, readIext5, writeIext5, bindIext5, iext5Command, readIext5Bytes, writeIext5Bytes},
    {makeIext6, readIext6, writeIext6, bindIext6, iext6Command, readIext6Bytes, writeIext6Bytes},
    {makeLogo, readLogo, writeLogo, bindLogo, logoCommand, readLogoBytes, writeLogoBytes},
    {makeGrid, readGrid, writeGrid, bindGrid, gridCommand},
    {makeChart, readChart, writeChart, bindChart, chartCommand, chartBytes, writeChartBytes},
};
constexpr auto groupKey = "_ecc_native_control";
constexpr auto handleKey = "_ecc_control_handle";
QHash<int, QPointer<QObject>> handles;
int lastHandle = 0;
} // namespace
int controlHandle(QObject *object) {
    if (!object)
        return 0;
    auto existing = object->property(handleKey).toInt();
    if (existing && handles.value(existing) == object)
        return existing;
    do {
        lastHandle = lastHandle == std::numeric_limits<int>::max() ? 1 : lastHandle + 1;
    } while (handles.contains(lastHandle));
    const auto id = lastHandle;
    object->setProperty(handleKey, id);
    handles.insert(id, object);
    QObject::connect(object, &QObject::destroyed, [id] { handles.remove(id); });
    return id;
}
QObject *controlFromHandle(int handle) {
    return handles.value(handle).data();
}
QWidget *makeExtension(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    int index = 0;
    for (const auto &api : implementations) {
        ++index;
        if (auto control = api.make(kind, settings, parent)) {
            control->setProperty(groupKey, index);
            return control;
        }
    }
    return nullptr;
}
const Extension *extension(QObject *object) {
    int index = object ? object->property(groupKey).toInt() : 0;
    if (index < 1 || index > int(std::size(implementations)))
        return nullptr;
    return &implementations[index - 1];
}
} // namespace e::rt
