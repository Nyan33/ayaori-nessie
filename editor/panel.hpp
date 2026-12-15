// SPDX-License-Identifier: GPL-3.0-only
// Companion adaptation of Ayaori's native chip panel; see NOTICE.
#pragma once
#include "ay_editor_state_v1.h"
#include <QWidget>
#include <memory>

namespace ay {
class AyPanel final : public QWidget {
public:
    explicit AyPanel(const AyEditorHostV1& host,const AyEditorStateV1* service);
    ~AyPanel() override;
    void refresh();
protected:
    void resizeEvent(QResizeEvent*) override;
    void hideEvent(QHideEvent*) override;
private:
    struct Impl;
    std::unique_ptr<Impl> d;
};
}
