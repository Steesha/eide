#include "extensions.hpp"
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
    {makeHtmlView,readHtmlView,writeHtmlView,bindHtmlView,htmlviewCommand},
    {makeVectorFrame,readVectorFrame,writeVectorFrame,bindVectorFrame,vectorframeCommand},
    {makeCodeEdit,readCodeEdit,writeCodeEdit,bindCodeEdit,codeeditCommand},
    {makeFigures,readFigures,writeFigures,bindFigures,figuresCommand,readFiguresBytes,writeFiguresBytes},
    {makeIext5,readIext5,writeIext5,bindIext5,iext5Command,readIext5Bytes,writeIext5Bytes},
    {makeIext6,readIext6,writeIext6,bindIext6,iext6Command,readIext6Bytes,writeIext6Bytes},
    {makeLogo,readLogo,writeLogo,bindLogo,logoCommand,readLogoBytes,writeLogoBytes},
    {makeGrid,readGrid,writeGrid,bindGrid,gridCommand},
    {makeChart,readChart,writeChart,bindChart,chartCommand,chartBytes,writeChartBytes},
};
constexpr auto groupKey="_ecc_native_control";
constexpr auto handleKey="_ecc_control_handle";
QHash<int,QPointer<QObject>> handles;
int lastHandle=0;
}
int controlHandle(QObject *object) {
    if(!object) return 0;
    auto existing=object->property(handleKey).toInt();
    if(existing && handles.value(existing)==object) return existing;
    do {
        lastHandle=lastHandle==std::numeric_limits<int>::max()?1:lastHandle+1;
    } while(handles.contains(lastHandle));
    const auto id=lastHandle;
    object->setProperty(handleKey,id);
    handles.insert(id,object);
    QObject::connect(object,&QObject::destroyed,[id]{handles.remove(id);});
    return id;
}
QObject *controlFromHandle(int handle) {
    return handles.value(handle).data();
}
QWidget *makeExtension(const QString &kind,const QJsonObject &settings,QWidget *parent) {
    int index=0;
    for(const auto &api:implementations) {
        ++index;
        if(auto control=api.make(kind,settings,parent)) {
            control->setProperty(groupKey,index);
            return control;
        }
    }
    return nullptr;
}
const Extension *extension(QObject *object) {
    int index=object?object->property(groupKey).toInt():0;
    if(index<1 || index>int(std::size(implementations))) return nullptr;
    return &implementations[index-1];
}
} // namespace e::rt
