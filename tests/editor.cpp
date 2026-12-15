// SPDX-License-Identifier: AGPL-3.0-only
// Test through loaded companion and processor exports, never by linking the panel.
#include "runtime.hpp"
#include "ay_editor_state_v1.h"
#include <QAbstractSlider>
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonObject>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <iostream>
#include <cstring>
#include <thread>
#include <memory>

namespace {
using namespace qa;
struct Context {
    Device instrument;
    U editing{},begins{},sets{},ends{},aborts{},starts{},stops{},key{},sounding{};
    U patches{},rejects{};
    bool invalid{};
    AyStateStampV1 stamp{3,5};
    Bytes before;
    explicit Context(const AyPluginV2& p):instrument(p){}
    static int32_t read(void* ctx,U id,float* v){
        auto& self=*static_cast<Context*>(ctx);
        return self.instrument.api.get(self.instrument.data,id,v)==AY_OK;
    }
    static int32_t edit(void* ctx,U stage,U id,float value){
        auto& s=*static_cast<Context*>(ctx);
        auto& dev=s.instrument;
        if(stage==AY_EDIT_BEGIN && !s.editing && dev.get(id)==value){
            s.editing=id;++s.begins;s.before=dev.save();return 1;
        }
        if(!s.editing || id!=s.editing){s.invalid=true;return 0;}
        switch(stage){
        case AY_EDIT_SET:
            ++s.sets;dev.set(id,value);return 1;
        case AY_EDIT_END:
            ++s.ends;s.editing=0;++s.stamp.revision;return dev.get(id)==value;
        case AY_EDIT_CANCEL:
            ++s.aborts;s.editing=0;dev.load(s.before);return 1;
        }
        return 0;
    }
    static int32_t preview(void* ctx,U id,U pitch,float velocity){
        auto& s=*static_cast<Context*>(ctx);
        if(velocity>0){
            if(!id || s.sounding || pitch>127 || velocity>1)s.invalid=true;
            s.sounding=id;s.key=pitch;++s.starts;
        }else{
            if(s.sounding!=id || pitch!=s.key)s.invalid=true;
            s.sounding=0;++s.stops;
        }
        return 1;
    }
    static U snapshot(void* ctx,AyStateStampV1* stamp,uint8_t* dst,U cap){
        auto& s=*static_cast<Context*>(ctx);
        if(!stamp || s.editing || cap>AY_MAX_STATE || (!dst && cap))return 0;
        auto& dev=s.instrument;
        auto size=dev.api.save(dev.data,dst,cap);
        if(size)*stamp=s.stamp;
        return size;
    }
    static int32_t apply(void* ctx,const AyStateStampV1* stamp,const uint8_t* expected,U n,
                         const uint8_t* next,U m){
        auto& s=*static_cast<Context*>(ctx);
        auto current=s.instrument.save();
        if(!stamp || s.editing || stamp->instance!=s.stamp.instance || stamp->revision!=s.stamp.revision ||
           current.size()!=n || !expected || std::memcmp(expected,current.data(),n) ||
           !next || !m || m>AY_MAX_STATE){++s.rejects;return 0;}
        Device check(s.instrument.api);
        if(check.api.load(check.data,next,m)!=AY_OK){++s.rejects;return 0;}
        if(check.save()!=current){
            s.instrument.load(check.save());s.before=std::move(current);
            ++s.stamp.revision;++s.patches;
        }
        return 1;
    }
};
QByteArray readFile(const QString& path){
    QFile file(path);check(file.open(QIODevice::ReadOnly),"read file");
    auto data=file.readAll();check(!data.isEmpty(),"empty resource");return data;
}
std::filesystem::path libPath(const QString& file){
#ifdef _WIN32
    return file.toStdWString();
#else
    return file.toStdString();
#endif
}
void pump(){
    for(U i=0;i<3;i++){qApp->processEvents();QCoreApplication::sendPostedEvents(nullptr,QEvent::DeferredDelete);}
}
template<class T> T* find(QWidget* panel,const QString& name){
    for(auto* obj:panel->findChildren<T*>(name))if(obj->isVisible())return obj;
    throw std::runtime_error("Missing visible field: "+name.toStdString());
}
void click(QWidget* panel,const QString& name){find<QPushButton>(panel,name)->click();pump();}
void test(const QDir& dir,bool full,const QString& shots){
    auto json=[&](const QString& name){return QJsonDocument::fromJson(readFile(dir.filePath(name))).object();};
    auto manifest=json("manifest.json"),editor=json("editor.json");
    check(editor.size()==9 && editor["format"]=="ayeditor" && editor["abi"].toInt()==1 &&
          editor["processorSha256"]==manifest["sha256"] && editor["id"]==manifest["id"] &&
          editor["backend"]=="qt6-widgets","descriptor");
    auto verify=[&](const QJsonObject& j,QString name,QString hash){
        auto path=dir.filePath(j[name].toString());
        check(QCryptographicHash::hash(readFile(path),QCryptographicHash::Sha256).toHex()==j[hash].toString().toLatin1(),
              "package pin");
        return path;
    };
    Library dsp(libPath(verify(manifest,"module","sha256")));
    Library companion(libPath(verify(editor,"module","sha256")));
    auto asset=readFile(verify(editor,"asset","assetSha256"));
    auto get=companion.find<AyEditorEntryV1>("ayaori_editor_v1");
    auto create=companion.find<AyCreateStateEditorV1>(AY_EDITOR_STATE_SYMBOL_V1);
    check(get && !get(0) && !get(2) && create && !companion.find<AyEntryV2>("ayaori_plugin_v2"),"separate entry");
    auto api=get(1);
    check(api && api->abi==1 && api->size==sizeof(*api) && !api->reserved &&
          std::string(api->id)=="org.ayaori.nessie","editor table");
    Context ctx(dsp.plugin());
    AyEditorHostV1 host{1,sizeof(host),&ctx,Context::read,Context::edit,Context::preview,nullptr,
                         reinterpret_cast<const uint8_t*>(asset.constData()),U(asset.size()),0};
    AyEditorStateV1 state{1,sizeof(state),&ctx,Context::snapshot,Context::apply};
    auto invalid=host;invalid.assetBytes--;
    check(!api->create(nullptr) && !api->create(&invalid) && !create(&host,nullptr),"host validation");
    auto bad=state;bad.size--;
    check(!create(&host,&bad),"short service");
    void* handle=full?create(&host,&state):api->create(&host);
    std::unique_ptr<void,decltype(api->destroy)> lifetime(handle,api->destroy);
    check(handle && !api->visible(handle),"creation");
    host.asset=nullptr;host.assetBytes=0;asset.fill('x');
    check(api->show(handle) && api->visible(handle),"show");
    pump();
    QPointer<QWidget> panel;
    for(auto* w:QApplication::topLevelWidgets())if(w->objectName()=="instrument" && w->isVisible())panel=w;
    check(panel && panel->isWindow(),"not a native window");
    std::thread worker([&]{
        if(api->show(handle) || api->visible(handle))ctx.invalid=true;
        api->close(handle);
    });
    worker.join();check(api->visible(handle) && !ctx.invalid,"non-UI callback");
    check(!panel->findChild<QPushButton*>("importPreset"),"no private preset picker");
    auto capture=[&](const QString& stem){
        if(!shots.isEmpty() && full)check(panel->grab().save(QDir(shots).filePath(stem+".png")),"capture");
    };
    for(int width:{360,490,660,820}){
        panel->resize(width,width==360?480:780);pump();
        for(U i=0;i<5;i++){
            click(panel,"lane"+QString::number(i));check(ctx.instrument.get(1000)==i,"lane");
            check(find<QPushButton>(panel,"lane"+QString::number(i))->isChecked(),"voice checkmark");
            auto* slot=find<QComboBox>(panel,"cartridge");check(slot->count()>=3,"preset picker");
            if(width==820 && i==4)capture("nessie-dpcm");
            if(width==360 && i==0)capture("nessie-compact");
        }
    }
    click(panel,"lane0");
    auto* slot=find<QComboBox>(panel,"cartridge");
    auto index=slot->findData(4u);check(index>=0,"minor coin");
    slot->setCurrentIndex(index);slot->activated(index);pump();
    check(ctx.instrument.get(1101)==4 && ctx.sounding,"cartridge");
    click(panel,"panic");check(!ctx.sounding,"panic");
    click(panel,"steps");
    auto* steps=find<QWidget>(panel,"macro");
    check(steps->isEnabled()==full,"macro gating");
    capture("nessie-steps");
    if(full){
        auto previous=ctx.instrument.save();
        QTest::keyClick(steps,Qt::Key_Plus);pump();
        check(ctx.patches==1 && ctx.before==previous && ctx.instrument.save()!=previous &&
              ctx.instrument.get(1101)==0,"step transaction");
        // Repeat keys can arrive in one UI turn. A first successful
        // transaction must not make its own next key look like a stale edit.
        QTest::keyClick(steps,Qt::Key_Right);
        QTest::keyClick(steps,Qt::Key_Plus);QTest::keyClick(steps,Qt::Key_Plus);
        QTest::keyClick(steps,Qt::Key_Enter);pump();
        auto* entry=find<QInputDialog>(panel,"");
        check(ctx.patches==3 && entry->intValue()==5,"step autorepeat or cell focus lost");
        panel->resize(430,550);pump();entry->setIntValue(6);entry->accept();pump();
        check(ctx.patches==4,"resize lost the modal step transaction");
        panel->resize(820,707);pump();
        ctx.instrument.load(previous);++ctx.stamp.revision;
        check(api->show(handle),"refresh");pump();
        check(find<QComboBox>(panel,"cartridge")->currentData().toUInt()==4,"undo patch sync");
    }
    click(panel,"sound");
    auto* knob=find<QAbstractSlider>(panel,"dial1");
    auto count=ctx.ends;
    knob->setSliderDown(true);knob->setValue(61);knob->setValue(53);knob->setSliderDown(false);pump();
    check(ctx.ends==count+1 && std::abs(ctx.instrument.get(1)-.53f)<1e-5,"one knob gesture");
    if(full){
        auto current=ctx.instrument.save();++ctx.stamp.revision;
        knob->setValue(44);pump();
        check(ctx.instrument.save()==current && ctx.ends==count+1,"stale revision accepted");
    }
    click(panel,"lane4");
    check(find<QPushButton>(panel,"sample")->isEnabled()==full,"DMC gating");
    if(full){
        QTemporaryDir tmp;check(tmp.isValid(),"temporary DMC directory");
        auto importPad=[&](int size,bool stale=false){
            QFile out(tmp.filePath("pad.dmc"));
            check(out.open(QIODevice::WriteOnly|QIODevice::Truncate) &&
                  out.write(QByteArray(size,char(0xaa)))==size,"write DMC fixture");
            out.close();
            click(panel,"sample");
            auto* dialog=find<QFileDialog>(panel,"loadSample");
            dialog->setDirectory(tmp.path());pump();
            find<QLineEdit>(dialog,"fileNameEdit")->setText("pad.dmc");pump();
            check(dialog->selectedFiles()==QStringList{out.fileName()},"set test file");
            if(stale)++ctx.stamp.revision;
            check(QMetaObject::invokeMethod(dialog,"accept",Qt::DirectConnection),"accept test file");
            pump();
        };
        auto old=ctx.instrument.save();
        const auto count=ctx.patches;
        for(int size:{2,4082}){
            importPad(size);
            check(ctx.instrument.save()==old && ctx.patches==count,"invalid DMC accepted");
        }
        importPad(4081,true);
        check(ctx.instrument.save()==old && ctx.patches==count,"stale DMC accepted");
        importPad(4081);
        check(ctx.patches==count+1 && ctx.before==old && ctx.instrument.save()!=old,"one DMC replacement");
        check(find<QComboBox>(panel,"cartridge")->currentText()=="User patch","DMC mislabeled as factory");
        const auto custom=ctx.instrument.save();
        click(panel,"sample");check(find<QFileDialog>(panel,"loadSample")->isVisible(),"DMC chooser absent");
        api->close(handle);pump();
        check(!api->visible(handle) && api->show(handle),"close pending DMC dialog");pump();
        check(ctx.instrument.save()==custom && ctx.patches==count+1,"cancelled chooser mutated patch");
    }
    auto* key=find<QWidget>(panel,"keys");
    QTest::keyClick(key,Qt::Key_A);check(ctx.sounding && ctx.key==36,"audition");
    QTest::keyClick(key,Qt::Key_Right);
    auto* pad=find<QSpinBox>(panel,"param12");pad->setFocus();pump();
    // The offscreen platform does not always return system focus after
    // accepting a dialog. Assert focus in this owner window instead.
    auto* focused=panel->focusWidget();
    check(focused && (focused==pad || pad->isAncestorOf(focused)),"focus prerequisite");
    pad->setValue(60);pump();
    check(find<QSpinBox>(panel,"param12")==pad && panel->focusWidget()==focused,"parameter edit stole focus");
    QTest::keyClick(key,Qt::Key_A);check(ctx.sounding && ctx.key==48,"octave changed after edit");
    panel->close();pump();check(!api->visible(handle) && !ctx.sounding,"native close");
    check(api->show(handle),"reopen");
    click(panel,"preview");QTest::qWait(210);check(ctx.sounding,"pattern preview");
    api->close(handle);api->close(handle);pump();
    check(ctx.begins==ctx.ends && ctx.sets==ctx.ends && !ctx.aborts && !ctx.invalid &&
          ctx.starts==ctx.stops && !ctx.sounding && !api->visible(handle),"lifecycle");
    lifetime.reset();pump();check(!panel,"window survived destroy");
    std::cout<<(full?"full":"basic")<<": "<<ctx.ends<<" edits, "<<ctx.patches<<" patches, "
             <<ctx.starts<<" balanced previews, 4 layouts\n";
}
}
int main(int argc,char** argv){
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc,argv);
    app.setQuitOnLastWindowClosed(false);
    try{
        const auto args=app.arguments();
        qa::check(args.size()>=2,"pass package");
        const auto shots=args.value(2);
        if(!shots.isEmpty())qa::check(QDir().mkpath(shots),"output directory");
        test(QDir(args[1]),false,shots);
        test(QDir(args[1]),true,shots);
        return 0;
    } catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
