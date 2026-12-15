// SPDX-License-Identifier: GPL-3.0-only
// Adaptation of Ayaori's native chip panel; see NOTICE.
#include "panel.hpp"
#include "instrument.hpp"
#include "faceplate.hpp"
#include <QScreen>
#include <QGuiApplication>
#include <QHideEvent>
#include <QInputDialog>
#include <QFileInfo>
#include <stdexcept>
#include <cmath>
#include <array>
#include <span>
#include <vector>
#include "hardware.hpp"
#include "keyboard.hpp"
#include "steps.hpp"
#include <QButtonGroup>
#include <QFileDialog>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QResizeEvent>
#include <QScrollArea>
#include <QShortcut>
#include <QSpinBox>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>

namespace ay {
using namespace ui;
using State=std::vector<uint8_t>;
using chipui::Instrument;
static void check(bool valid,const char* why) {
    if(!valid)throw std::runtime_error(why);
}
static bool applies(const AyParam& p,U lane) {
    return p.lanes ? lane<AY_MAX_LANES && (p.lanes&(1u<<lane)) : lane==AY_GLOBAL;
}

namespace {
// Keep native spin-box hit testing and accessibility. Paint contrast-safe
// chevrons ourselves: some platform themes draw black arrows on graphite.
class StepBox final : public QSpinBox {
public:
    using QSpinBox::QSpinBox;
protected:
    void paintEvent(QPaintEvent* e) override {
        QSpinBox::paintEvent(e);
        QStyleOptionSpinBox opt;initStyleOption(&opt);
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);
        for(bool up:{true,false}) {
            auto sub=up?QStyle::SC_SpinBoxUp:QStyle::SC_SpinBoxDown;
            auto r=style()->subControlRect(QStyle::CC_SpinBox,&opt,sub,this);
            p.fillRect(r.adjusted(0,0,-1,-1),underMouse() && r.contains(mapFromGlobal(QCursor::pos()))?
                QColor("#404751"):QColor("#2b3038"));
            bool enabled=up?value()<maximum():value()>minimum();
            p.setPen(QPen(QColor(enabled?"#dae0e8":"#69717e"),1.4,Qt::SolidLine,Qt::RoundCap));
            QPointF c=r.center();
            double dy=up?1.4:-1.4;
            p.drawLine(c+QPointF(-2.8,dy),c-QPointF(0,dy));
            p.drawLine(c-QPointF(0,dy),c+QPointF(2.8,dy));
        }
    }
};
}

struct AyPanel::Impl {
    AyPanel& panel;
    Instrument device;
    const AyApi& api=device.api;
    AyEditorHostV1 host;
    AyEditorStateV1 service{};
    AyStateStampV1 stamp{};
    State confirmed;
    std::array<U,AY_MAX_LANES> patch{};
    bool dragging=false,loading=false;
    U pendingId{};
    float pendingValue{};
    bool many=false;
    QTimer monitor,release,phrase;
    U auditionId{},sounding{},step{};
    int note{},soundingKey{};
    QLabel* hint{};
    QColor accent;
    U channel{};
    Chassis* face{};
    Keyboard* keys{};
    QGridLayout* rail{};
    std::vector<QPushButton*> laneButtons;
    QPushButton *sound,*sequence,*master,*extra;
    QScrollArea* scroll{};
    QString page="Sound";
    Steps* grid{};
    int columns{};
    std::array<QWidget*,AY_MAX_PARAMS> inputs{};
    std::array<const AyParam*,AY_MAX_PARAMS> params{};

    explicit Impl(AyPanel& owner,const AyEditorHostV1& base,const AyEditorStateV1* state):
        panel(owner),host(base),accent("#ff8b79") {
        if(state)service=*state;
        auto image=chipui::faceplate(base.asset,base.assetBytes);
        check(!image.isNull(),"invalid faceplate");
        host.asset=nullptr;host.assetBytes=0;
        panel.setWindowTitle(name(api.name));
        panel.setAttribute(Qt::WA_QuitOnClose,false);
        for(U j=0;j<api.param_count;j++) {
            auto& p=api.params[j];
            check(p.id<AY_MAX_PARAMS,"panel parameter ID exceeds range");
            params[p.id]=&p;
        }
        panel.setObjectName("instrument");
        panel.setMinimumSize(360,440);
        panel.setFont(type(12,false));
        panel.setStyleSheet(QString(R"(
#instrument {background:#17191d; color:#e7e9ed;}
#instrument QWidget {color:#e7e9ed;}
#instrument QLabel {background:transparent;color:#c7ccd2;}
#instrument QPushButton {border:none;border-radius:4px;padding:3px 6px;background:#292d34;}
#instrument QPushButton:hover {background:#373d46;}
#instrument QPushButton:checked {color:#141618;background:%1;font-weight:600;}
#instrument QPushButton:disabled {color:#727881;}
#instrument QComboBox,#instrument QSpinBox {border:1px solid #444a53;border-radius:4px;background:#24282e;
    padding:3px 6px; min-height:20px;selection-background-color:%1;selection-color:#101419;}
#instrument QComboBox QAbstractItemView {background:#22262d;color:#eef2f5;selection-background-color:%1;selection-color:#141619;}
#instrument QSpinBox:focus,#instrument QPushButton:focus,#instrument QComboBox:focus {border:1px solid %1;}
#instrument QComboBox#cartridge {background:transparent;border:none;padding:0;min-height:0;}
#instrument QScrollArea {border:0;background:#17191d;}
#instrument QScrollBar:vertical {width:9px;background:#191c20;}
#instrument QScrollBar::handle:vertical {background:#515864;border-radius:4px;min-height:14px;}
#instrument QScrollBar::add-line:vertical,#instrument QScrollBar::sub-line:vertical {height:0;}
)").arg(accent.name()));
        auto* layout=new QVBoxLayout(&panel);
        layout->setContentsMargins(6,7,6,6);layout->setSpacing(2);
        rail=new QGridLayout;rail->setContentsMargins(8,0,8,0);rail->setSpacing(3);
        layout->addLayout(rail);
        for(U i=0;i<api.lane_count;i++) {
            QString caption=name(api.lanes[i].name);
            auto* b=button(caption,"lane"+QString::number(i),true);
            auto tip=caption+"  ·  Select for Piano Roll and MIDI 1";
            if(i)tip+="  ·  MIDI "+QString::number(i+1)+" plays this voice directly";
            b->setToolTip(tip);
            b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            b->setMinimumWidth(38);
            laneButtons.push_back(b);rail->addWidget(b,0,int(i));
            QObject::connect(b,&QPushButton::clicked,&panel,[this,i]{
                stop();
                if(channel!=i) {
                    begin();
                    if(device.setLane(i))track(1000,float(i));
                    commit();
                }
                select(device.lane());
            });
        }
        face=new Chassis(std::move(image),&panel);layout->addWidget(face);
        auto* nav=new QHBoxLayout;nav->setContentsMargins(8,0,8,0);nav->setSpacing(3);
        layout->addLayout(nav);
        auto tab=[&](QString text) {
            auto* b=button(text,text.toLower(),true);
            nav->addWidget(b);
            QObject::connect(b,&QPushButton::clicked,&panel,[this,b]{page=b->text();detail();});
            return b;
        };
        sound=tab("Sound");sequence=tab("Steps");extra=tab("Pads");master=tab("Clock");
        nav->addStretch();
        hint=new QLabel(&panel);
        hint->setObjectName("editorHint");hint->setWordWrap(true);
        hint->hide();layout->addWidget(hint);
        if(!service.read)message("Basic controls · Update Studio for full editing and sample import.");
        scroll=new QScrollArea(&panel);scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setMinimumHeight(78);layout->addWidget(scroll,1);
        keys=new Keyboard(accent,&panel);layout->addWidget(keys);
        keys->play=[this](int midi){play(midi,false);};
        QObject::connect(face->slot,&QComboBox::activated,&panel,[this](int index){
            auto id=face->slot->itemData(index).toUInt();
            if(!id)return;
            begin();
            if(api.patch(device.data,channel,id)==AY_OK){
                track(Instrument::idFor(channel,0),float(id));
                if(commit())play(defaultKey(),false);
                select(channel);
            } else {dragging=false;refresh(true);}
        });
        QObject::connect(face->play,&QPushButton::clicked,&panel,[this]{
            play(defaultKey(),true);
        });
        QObject::connect(face->halt,&QPushButton::clicked,&panel,[this]{stop();});
        for(auto* dial:face->knobs) {
            QObject::connect(dial,&QAbstractSlider::sliderPressed,&panel,[this]{begin();});
            QObject::connect(dial,&QAbstractSlider::sliderReleased,&panel,[this]{commit();});
            QObject::connect(dial,&QAbstractSlider::valueChanged,&panel,[this,dial]{
                if(!dial->isSliderDown()) begin();
                edit(dial->parameter->id,dial->units());
                if(!dial->isSliderDown())commit();
            });
        }
        release.setSingleShot(true);
        QObject::connect(&release,&QTimer::timeout,&panel,[this]{off();});
        QObject::connect(&phrase,&QTimer::timeout,&panel,[this]{
            static constexpr int contour[]{0,7,12,10,7,3,5,0};
            if(step>=std::size(contour)){phrase.stop();return;}
            strike(note+contour[step++]);
        });
        auto* audition=new QShortcut(QKeySequence(Qt::Key_Space),&panel);
        QObject::connect(audition,&QShortcut::activated,&panel,[this]{play(defaultKey(),true);});
        auto* panic=new QShortcut(QKeySequence(Qt::Key_Escape),&panel);
        QObject::connect(panic,&QShortcut::activated,&panel,[this]{stop();});
        fit(panel.width());
        check(refresh(true),"cannot synchronize chip");
        QObject::connect(&monitor,&QTimer::timeout,&panel,[this]{
            if(panel.isVisible() && !dragging && !loading)refresh(false);
        });
        monitor.start(150);
    }
    U defaultKey() const {return channel==4 ? 36 : 60;}
    QPushButton* button(QString label,QString object,bool checkable=false) {
        auto* b=new QPushButton(label,&panel);
        b->setObjectName(object);b->setCheckable(checkable);b->setFixedHeight(29);
        b->setCursor(Qt::PointingHandCursor);
        return b;
    }
    void fit(int width) {
        face->setFixedHeight(qRound((width-12)*520./1200));
        const int next=width<480?2:width<680?3:4;
        // Do not destroy a Steps editor with a live numeric dialog, or
        // discard a drag on resize. Reflow after the transaction finishes.
        if(columns!=next && !dragging) {columns=next;if(scroll && scroll->widget())detail();}
    }
    bool supported(U id) const {
        auto* p=params[id];
        return p && (!p->lanes || p->lanes&(1u<<channel));
    }
    U target(U id) const {return params[id]->lanes?channel:AY_GLOBAL;}
    float get(U id) const {
        float v=0;check(supported(id) && api.get(device.data,target(id),id,&v)==AY_OK,"bad panel binding");return v;
    }
    void off() {
        release.stop();
        if(sounding)host.preview(host.context,sounding,U(soundingKey),0);
        sounding=0;
    }
    void stop() {phrase.stop();off();}
    void strike(int midi) {
        off();
        if(!++auditionId)++auditionId;
        if(host.preview(host.context,auditionId,U(midi),.85f)){
            soundingKey=midi;sounding=auditionId;release.start(phrase.isActive()?120:350);
        }
    }
    void play(int midi,bool riff){
        stop();note=midi;step=1;
        if(riff)phrase.start(165);
        strike(midi);
    }
    void message(const QString& text) {
        hint->setText(text);hint->setVisible(!text.isEmpty());
    }
    bool mapped(U lane,U id) const {
        return service.read || Instrument::idFor(lane,id);
    }
    bool readDirect(U id,float& value) const {
        return id && host.read(host.context,id,&value) && std::isfinite(value);
    }
    bool basicRefresh(bool force) {
        float raw=0;
        if(!readDirect(1000,raw) || raw<0 || raw>=api.lane_count || std::trunc(raw)!=raw)return false;
        U lane=U(raw);
        if(lane!=device.lane()){if(!device.setLane(lane))return false;force=true;}
        if(readDirect(Instrument::idFor(lane,0),raw)) {
            U preset=0;
            for(U j=0;j<api.patch_count;++j) {
                auto p=api.patches[j];
                if(raw==p.id && (p.lanes&(1u<<lane)))preset=p.id;
            }
            if(preset!=patch[lane]) {
                if(preset && api.patch(device.data,lane,preset)!=AY_OK)return false;
                patch[lane]=preset;force=true;
            }
        }
        for(U j=0;j<api.param_count;++j) {
            const auto& p=api.params[j];
            U target=p.lanes?lane:AY_GLOBAL;
            if(!applies(p,target))continue;
            U id=Instrument::idFor(target,p.id);
            if(!id)continue;
            if(!readDirect(id,raw))return false;
            float old=0;
            if(api.get(device.data,target,p.id,&old)!=AY_OK)return false;
            if(old!=raw) {
                if(api.set(device.data,target,p.id,raw)!=AY_OK)return false;
                if(p.id==10)force=true;
            }
        }
        if(force)select(lane);else sync();
        return true;
    }
    static bool same(AyStateStampV1 a,AyStateStampV1 b) {
        return a.instance==b.instance && a.revision==b.revision && a.instance && a.revision;
    }
    bool refresh(bool force) {
        if(dragging || loading)return false;
        if(!service.read)return basicRefresh(force);
        AyStateStampV1 next{};
        U n=service.read(service.context,&next,nullptr,0);
        if(!n || n>AY_MAX_STATE || !next.instance || !next.revision)return false;
        if(!force && same(stamp,next))return true;
        State data(n);
        if(service.read(service.context,&next,data.data(),n)!=n ||
           !next.instance || !next.revision || !device.load(data))return false;
        stamp=next;confirmed=std::move(data);
        for(U i=0;i<api.lane_count;++i)patch[i]=device.patch(i);
        select(device.lane());
        return true;
    }
    bool current() const {
        if(!service.read)return true;
        AyStateStampV1 now{};
        if(confirmed.empty() || confirmed.size()>AY_MAX_STATE)return false;
        const auto count=U(confirmed.size());
        auto copy=std::make_unique<uint8_t[]>(count);
        return service.read(service.context,&now,copy.get(),count)==count
            && same(stamp,now) && !std::memcmp(copy.get(),confirmed.data(),count);
    }
    bool gesture(U id,float value) const {
        float old=0;
        if(!readDirect(id,old))return false;
        if(value==old)return true;
        if(!host.edit(host.context,AY_EDIT_BEGIN,id,old))return false;
        if(host.edit(host.context,AY_EDIT_SET,id,value) &&
           host.edit(host.context,AY_EDIT_END,id,value))return true;
        host.edit(host.context,AY_EDIT_CANCEL,id,old);
        return false;
    }
    void begin() {dragging=true;pendingId=0;many=false;}
    void track(U id,float value) {
        if(!id || (pendingId && pendingId!=id))many=true;
        pendingId=id;pendingValue=value;
    }
    bool commit() {
        if(!dragging)return false;
        dragging=false;
        bool ok=false;
        if(current()) {
            if(pendingId && !many)ok=gesture(pendingId,pendingValue);
            else if(service.apply){
                const auto next=device.save();
                ok=service.apply(service.context,&stamp,confirmed.data(),U(confirmed.size()),
                    next.data(),U(next.size()))==1;
            } else ok=!many;
        }
        if(!ok)message("Edit not applied. The host patch changed or this edit is unavailable.");
        else if(service.read)message({});
        // Auto-repeat can send several key events in one UI turn. Read the
        // accepted bytes and stamp now so our next key never rejects its
        // own predecessor as stale. Defer rebuilding or reflowing widgets.
        if(ok && service.read){
            AyStateStampV1 next{};
            State data(confirmed.size());
            if(service.read(service.context,&next,data.data(),U(data.size()))==data.size() &&
               next.instance==stamp.instance && next.revision && device.load(data)){
                stamp=next;confirmed=std::move(data);
            }
        }
        QTimer::singleShot(0,&panel,[this]{
            if(!dragging && !loading){refresh(true);fit(panel.width());}
        });
        return ok;
    }
    void edit(U id,float value) {
        if(value==get(id))return;
        if(api.set(device.data,target(id),id,value)!=AY_OK)return;
        track(Instrument::idFor(target(id),id),value);
        sync();
    }
    void select(U lane) {
        if(lane>=api.lane_count)return;
        const bool changed=channel!=lane || !scroll->widget();
        channel=lane;
        for(U i=0;i<api.lane_count;i++)laneButtons[i]->setChecked(i==lane);
        if(changed)keys->reset(channel==4?36:48);
        QSignalBlocker block(face->slot);
        face->slot->clear();
        if(!patch[lane]) face->slot->addItem("User patch",0u);
        for(U j=0;j<api.patch_count;j++) {
            auto& p=api.patches[j];
            if(p.lanes&(1u<<lane))face->slot->addItem(name(p.name),p.id);
        }
        face->slot->setCurrentIndex(face->slot->findData(patch[lane]));
        face->slot->setToolTip(name(api.lanes[lane].name)+" cartridge  ·  choose a preset");
        extra->setVisible(lane==4);
        if(page=="Pads" && lane!=4)page="Sound";
        if(changed)detail();else sync();
    }
    void sync() {
        auto assign=[&](int pos,U id,QString title) {
            face->knobs[pos]->assign(*params[id],get(id),title);
            face->knobs[pos]->setEnabled(mapped(target(id),id));
        };
        assign(0,1,"OUTPUT");
        if(channel<2) {assign(1,4,"DUTY");assign(2,13,"LEVEL");}
        if(channel==2) {assign(1,15,"LINEAR");assign(2,14,"LENGTH");}
        if(channel==3) {assign(1,16,"PERIOD");assign(2,13,"LEVEL");}
        if(channel==4) {assign(1,10,"RATE");assign(2,12,"DAC");}
        assign(3,120,"STEPS");
        for(U id=1;id<AY_MAX_PARAMS;++id) if(inputs[id] && supported(id)) {
            auto* field=inputs[id];
            QSignalBlocker lock(field);
            if(auto* box=qobject_cast<QComboBox*>(field))box->setCurrentIndex(int(get(id)-params[id]->minimum));
            else if(auto* spin=qobject_cast<QSpinBox*>(field))
                spin->setValue(qRound(get(id)*(id==1?100:1)));
        }
        if(grid)grid->update();
    }
    void chooseSample() {
        if(!service.read || loading || dragging)return;
        auto* dialog=new QFileDialog(&panel,"Load sample");
        dialog->setObjectName("loadSample");
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setFileMode(QFileDialog::ExistingFile);
        dialog->setNameFilter("DPCM (*.dmc)");
        loading=true;
        QObject::connect(dialog,&QFileDialog::finished,&panel,[this,dialog](int result){
            loading=false;
            if(result!=QDialog::Accepted || !panel.isVisible() || dialog->selectedFiles().size()!=1)return;
            const auto path=dialog->selectedFiles().first();
            QFile file(path);QFileInfo info(path);
            const U limit=api.max_sample_bytes;
            if(!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly) ||
               file.size()<=0 || file.size()>limit) {
                message("Import failed: choose a valid local file within the size limit.");return;
            }
            auto bytes=file.read(limit+1);
            const auto* src=reinterpret_cast<const uint8_t*>(bytes.constData());
            if(file.error()!=QFileDevice::NoError || bytes.isEmpty() || bytes.size()>limit ||
               bytes.size()!=file.size() || !file.atEnd()) {
                message("Import failed: could not read the entire file.");return;
            }
            begin();many=true;
            bool valid=device.replacePad(src,U(bytes.size()));
            if(valid)commit();
            else {
                dragging=false;
                message("Use a 1 + 16n byte DMC sample, up to 4081 bytes.");
            }
        });
        dialog->open();
    }
    void detail() {
        inputs.fill(nullptr);grid=nullptr;
        if(auto* old=scroll->takeWidget()) {old->hide();old->deleteLater();}
        auto* body=new QWidget;
        body->setObjectName("detail");body->setStyleSheet("#detail {background:#17191d;}");
        auto* layout=new QVBoxLayout(body);layout->setContentsMargins(9,4,9,3);layout->setSpacing(4);
        for(auto* b:{sound,sequence,extra,master}) b->setChecked(b->text()==page);
        auto* fields=new QGridLayout;fields->setVerticalSpacing(3);fields->setHorizontalSpacing(8);
        layout->addLayout(fields);
        auto field=[&](const AyParam& p,int slot) {
            auto* column=new QWidget(body);
            auto* v=new QVBoxLayout(column);v->setContentsMargins(0,0,0,0);v->setSpacing(2);
            auto* title=new QLabel(name(p.name),column);
            title->setFont(type(11));v->addWidget(title);
            auto onEdit=[this,id=p.id](float val) {
                begin();edit(id,val);commit();
            };
            QWidget* input;
            if(p.labels) {
                auto* box=new QComboBox(column);
                box->addItems(name(p.labels).split('|'));box->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
                QObject::connect(box,&QComboBox::activated,&panel,[onEdit,min=p.minimum](int idx){onEdit(min+idx);});
                input=box;
            } else {
                auto* spin=new StepBox(column);spin->setKeyboardTracking(false);
                int factor=p.id==1?100:1;
                spin->setRange(qRound(p.minimum*factor),qRound(p.maximum*factor));
                if(p.id==1)spin->setSuffix(" %");

                if(p.id==121)spin->setSuffix(" Hz");
                if(p.minimum==0 && !pretty(p,0).startsWith("0"))
                    spin->setSpecialValueText(pretty(p,0));
                QObject::connect(spin,&QSpinBox::valueChanged,&panel,[onEdit,factor](int x){onEdit(float(x)/factor);});
                input=spin;
            }
            input->setEnabled(mapped(target(p.id),p.id));
            input->setObjectName("param"+QString::number(p.id));
            input->setAccessibleName(name(p.name));
            auto tip=name(p.name)+"  ·  "+QString::number(p.minimum)+" … "+QString::number(p.maximum);
            if(p.id==1)tip="Output level  ·  0 … 100 %";
            if(p.id>=24 && p.id<=27)tip+="  ·  16 inherits the channel bit rate";
            if(p.id==16)tip+="  ·  16 selects the period by MIDI key";
            if(p.id==18)tip+="  ·  choose this before loading a DMC sample";
            if(p.id==122)tip+="  ·  0 plays once, other values are 1-based steps";
            input->setToolTip(tip);
            title->setBuddy(input);inputs[p.id]=input;v->addWidget(input);
            fields->addWidget(column,slot/columns,slot%columns);
        };
        int count=0;
        for(U j=0;j<api.param_count;j++) {
            auto& p=api.params[j];
            if(!supported(p.id) || (p.flags&AY_MACRO))continue;
            const auto group=name(p.group);
            if(page=="Steps" && group=="Sequence")field(p,count++);
            if(page=="Clock" && group=="Master")field(p,count++);
            if(page=="Pads" && group=="Pads")field(p,count++);
            if(page=="Sound" && (group=="Tone" || group=="Sweep" || group=="Sample"))field(p,count++);
        }
        for(int i=0;i<columns;i++) fields->setColumnStretch(i,1);
        if(page=="Steps") {
            grid=new Steps(accent,body);
            grid->setEnabled(bool(service.read));
            grid->value=[this](U id){return get(id);};
            grid->begin=[this]{begin();};
            grid->commit=[this]{commit();};
            grid->set=[this](U id,int val){edit(id,float(val));};
            auto lane=[this](U id){return supported(id)?params[id]:nullptr;};
            grid->bind(lane(128),lane(144),lane(160));
            layout->addWidget(grid);
        }
        if(page=="Sound" && channel==4) {
            auto* load=button("Load DMC into selected pad…","sample");
            layout->addWidget(load);
            load->setEnabled(bool(service.read));
            QObject::connect(load,&QPushButton::clicked,&panel,[this]{chooseSample();});
        }
        layout->addStretch();scroll->setWidget(body);sync();
    }
};

AyPanel::AyPanel(const AyEditorHostV1& host,const AyEditorStateV1* service)
    :QWidget(nullptr,Qt::Window),d(std::make_unique<Impl>(*this,host,service)) {
    const auto space=screen()->availableGeometry().size();
    resize(qBound(360,space.width()-32,820),qBound(440,space.height()-70,780));
}
AyPanel::~AyPanel() {d->stop();}
void AyPanel::refresh(){d->refresh(true);}
void AyPanel::hideEvent(QHideEvent* e) {
    d->stop();d->dragging=false;
    for(auto* dialog:findChildren<QFileDialog*>())dialog->reject();
    for(auto* dialog:findChildren<QInputDialog*>())dialog->reject();
    QWidget::hideEvent(e);
}
void AyPanel::resizeEvent(QResizeEvent* e){QWidget::resizeEvent(e);if(d)d->fit(e->size().width());}
}
