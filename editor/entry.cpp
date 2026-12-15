// SPDX-License-Identifier: GPL-3.0-only
#include "panel.hpp"
#include "ay_editor_export.h"
#include <QApplication>
#include <QThread>

namespace {
bool uiThread() noexcept {
    auto* app=qobject_cast<QApplication*>(QCoreApplication::instance());
    return app && QThread::currentThread()==app->thread();
}
void* create(const AyEditorHostV1* host,const AyEditorStateV1* state) noexcept {
    if(!uiThread() || !host || host->abi!=AY_EDITOR_ABI_V1 || host->size<sizeof(*host) ||
       host->reserved || !host->read || !host->edit || !host->preview ||
       !host->asset || !host->assetBytes)return nullptr;
    if(state && (state->abi!=AY_EDITOR_STATE_ABI_V1 || state->size<sizeof(*state) ||
                 !state->read || !state->apply))return nullptr;
    try{return new ay::AyPanel(*host,state);}catch(...){return nullptr;}
}
void* createBase(const AyEditorHostV1* host) noexcept {return create(host,nullptr);}
int32_t show(void* handle) noexcept {
    if(!uiThread() || !handle)return 0;
    try {
        auto* panel=static_cast<ay::AyPanel*>(handle);
        panel->refresh();
        if(panel->isMinimized())panel->showNormal();else panel->show();
        if(QApplication::platformName()!="offscreen") {
            panel->raise();panel->activateWindow();
        }
        return panel->isVisible()?1:0;
    } catch(...) {return 0;}
}
int32_t visible(const void* handle) noexcept {
    return uiThread() && handle && static_cast<const ay::AyPanel*>(handle)->isVisible();
}
void closeEditor(void* handle) noexcept {
    if(uiThread() && handle)static_cast<ay::AyPanel*>(handle)->close();
}
void destroy(void* handle) noexcept {
    if(!uiThread() || !handle)return;
    auto* panel=static_cast<ay::AyPanel*>(handle);
    panel->close();delete panel;
}
constexpr AyEditorV1 api{AY_EDITOR_ABI_V1,sizeof(AyEditorV1),0,0,
    CHIP_EDITOR_ID,createBase,show,visible,closeEditor,destroy};
}
extern "C" AY_EDITOR_EXPORT const AyEditorV1* ayaori_editor_v1(uint32_t requested) {
    return requested==AY_EDITOR_ABI_V1?&api:nullptr;
}
extern "C" AY_EDITOR_EXPORT void* ayaori_editor_state_v1(const AyEditorHostV1* host,
                                                     const AyEditorStateV1* state) {
    return state?create(host,state):nullptr;
}
