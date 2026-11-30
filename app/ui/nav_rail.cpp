// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/nav_rail.hpp"

#include "ui/theme.hpp"

#include "wnk/render/renderer.hpp"

#include <algorithm>
#include <utility>

namespace vplayer::ui {

using namespace wnk::ui;
namespace input = wnk::input;

namespace {
constexpr float kItemH = 84, kRadius = 22, kBar = 6, kIcon = 38, kLabel = 30;
const Color kInk = Color::hex(0x0B0B0FFF);
}  // namespace

class NavRail::NavItem : public Row {
 public:
    NavItem(const Item &item, std::function<void(Ui &)> on_pick)
        : Row(24), icon_(item.icon), on_pick_(std::move(on_pick)) {
        set_height(Dim::fixed(kItemH));
        set_padding(Insets{24, 0, 24, 0});
        set_focusable(true);
        set_focus_ring(false);  // the white fill is the focus
        accessible_label = item.label;
        name = item.name;
        img_ = &add<ImageView>("");
        img_->set_fit(ImageFit::Contain);
        img_->set_size(kIcon, kIcon);
        img_->set_align(Align::Start, Align::Center);
        label_ = &add<Label>(item.label);
        label_->set_font_size(kLabel);
        label_->set_bold(true);
        label_->set_align(Align::Start, Align::Center);
        restyle();
    }

    void set_current(bool on) {
        current_ = on;
        restyle();
    }

    bool on_action(Ui &ui, const input::ActionEvent &e) override {
        if (e.action != input::Action::Confirm) return false;
        if (e.phase == input::Phase::Press) on_pick_(ui);
        return true;
    }

 protected:
    void on_focus_changed(Ui &, bool focused) override {
        focused_ = focused;
        restyle();
    }
    void draw(Ui &ui) override {
        Row::draw(ui);
        if (!current_ || focused_) return;
        const wnk::Rect f = frame();
        ui.renderer().fill_rect({f.x, f.y + 14, kBar, f.h - 28}, ui.fade(col::accent), kBar / 2);
    }

 private:
    void restyle() {
        const char *shade = focused_ ? "-dark" : current_ ? "-accent" : "";
        img_->set_url(icon(("nav-" + icon_ + shade).c_str()));
        label_->set_color(focused_ ? kInk : current_ ? col::text : col::text_soft);
        if (focused_) {
            set_background(col::text, kRadius);
        } else if (current_) {
            set_background(col::raised_focused, kRadius);
        } else {
            set_background(Color::hex(0x00000000), kRadius);
        }
    }

    std::string icon_;
    std::function<void(Ui &)> on_pick_;
    ImageView *img_ = nullptr;
    Label *label_ = nullptr;
    bool current_ = false, focused_ = false;
};

NavRail::NavRail(std::vector<Item> items, Item bottom, Handler on_pick, std::function<void(Ui &)> on_right)
    : Column(10), on_right_(std::move(on_right)) {
    set_width(Dim::fixed(metric::rail_w));
    set_height(Dim::fill());
    set_background(col::panel);
    set_padding(Insets{48, 56, 28, 56});
    // Coming back into the rail lands on the item focused last (the current section, after a pick).
    set_focus_scope(false, true);

    auto &brand = add<Row>(18);
    brand.set_padding(Insets{12, 0, 0, 36});
    auto &mark = brand.add<ImageView>(icon("logo-pylon"));
    mark.set_size(64, 64);
    mark.set_fit(ImageFit::Contain);
    mark.set_align(Align::Start, Align::Center);
    auto &word = brand.add<Label>("Pylon");
    word.set_font_size(40);
    word.set_bold(true);
    word.set_align(Align::Start, Align::Center);
    brand.set_height(Dim::fixed(72 + 36));

    auto pick = [this, on_pick](int index) { return [on_pick, index](Ui &ui) { on_pick(ui, index); }; };
    for (size_t i = 0; i < items.size(); ++i) items_.push_back(&add<NavItem>(items[i], pick(static_cast<int>(i))));
    add<View>().set_height(Dim::fill());
    items_.push_back(&add<NavItem>(bottom, pick(static_cast<int>(items.size()))));
}

void NavRail::set_current(int index) {
    current_ = index;
    for (size_t i = 0; i < items_.size(); ++i) items_[i]->set_current(static_cast<int>(i) == index);
}

View &NavRail::item(int index) { return *items_.at(static_cast<size_t>(index)); }

bool NavRail::on_action(Ui &ui, const input::ActionEvent &e) {
    using input::Action;
    const auto it = std::find(items_.begin(), items_.end(), ui.focused());
    if (it == items_.end()) return Column::on_action(ui, e);
    const auto at = static_cast<size_t>(it - items_.begin());
    if (e.action == Action::Right) {
        if (e.phase == input::Phase::Press && on_right_) on_right_(ui);
        return true;
    }
    if (e.action == Action::Left) return true;  // the screen's edge
    if (e.action != Action::Up && e.action != Action::Down) return Column::on_action(ui, e);
    // Along the list (the spacer before Settings is skipped); the ends stay put.
    const bool up = e.action == Action::Up;
    if ((up && at == 0) || (!up && at + 1 == items_.size())) return true;
    if (e.phase == input::Phase::Release) return true;
    ui.focus(items_[up ? at - 1 : at + 1]);
    return true;
}

}  // namespace vplayer::ui
