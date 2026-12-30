#pragma once
// 창 둘을 나란히 놓기(Issue #175). 창은 창 크기 바꾸기와 같은 찾기로 찾고, 놓는 것은 작업 환경 묶음의 놓기(bundlewin::place)를 부른 쪽이 넣는다.
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include "tasks.hpp"

namespace pairs {

struct Executor : pc::Executor {
    using Place = std::function<pc::Done(const pc::Target& t, const std::string& spot, const pc::Target& on)>;  // spot: left, right. on: 이 창이 있는 모니터에 놓는다
    Executor(std::shared_ptr<pc::Executor> b, Place p) : base(b ? std::move(b) : std::make_shared<pc::Executor>()), place(std::move(p)) {}
    std::shared_ptr<pc::Executor> base; Place place;
    bool supports(pc::Action a) const override { return a == pc::Action::WindowPair ? base->supports(pc::Action::WindowRestore) : base->supports(a); }

    pc::Found find(pc::Action a, const std::string& words) override {  // "왼쪽 창 > 오른쪽 창"
        if (a != pc::Action::WindowPair) return base->find(a, words);
        size_t gt = words.find('>'); if (std::count(words.begin(), words.end(), '>') == 3) gt = words.find('>', gt + 1);  // 둘 다 "말한 이름 > 원래 이름"으로 적었다
        const std::string one = pc::trimmed(words.substr(0, gt)), two = gt == std::string::npos ? std::string() : pc::trimmed(words.substr(gt + 1));
        if (one.empty() || two.empty() || std::count(two.begin(), two.end(), '>') != std::count(one.begin(), one.end(), '>')) return {pc::Failure::NoTarget, "나란히 놓을 창 둘을 말해 줘.", {}};
        const pc::Found l = base->find(pc::Action::WindowRestore, one), r = base->find(pc::Action::WindowRestore, two);
        for (const auto& [f, name] : {std::pair<const pc::Found&, const std::string&>{l, one}, {r, two}}) if (f.fail != pc::Failure::None) return {f.fail, (name.rfind("window:", 0) == 0 ? "" : name + ": ") + f.why, {}};
        pc::Found f; const bool same = pc::squash(one) == pc::squash(two);
        for (size_t i = 0; i < l.items.size(); ++i) for (size_t k = same ? i + 1 : 0; k < r.items.size(); ++k) {  // 같은 이름 둘이면 한 짝을 두 번 보이지 않는다
            if (l.items[i].window == r.items[k].window) continue;
            pc::Target t = l.items[i]; t.path = r.items[k].label; t.to = pc::windowRef(r.items[k]); t.label = l.items[i].label + " | " + r.items[k].label; t.unsure = t.unsure || r.items[k].unsure;
            f.items.push_back(t);
        }
        return f.items.empty() ? pc::Found{pc::Failure::NoTarget, "창이 하나뿐이라 나란히 놓지 못해.", {}} : f;
    }

    pc::Done run(pc::Action a, const pc::Target& t) override {
        if (a != pc::Action::WindowPair) return base->run(a, t);
        pc::Target right = pc::windowOf(t.to); right.label = t.path;
        if (!right.window) return {pc::Failure::NoTarget, "오른쪽에 놓을 창을 알 수 없어."};
        const pc::Done l = place(t, "left", t);
        if (l.fail != pc::Failure::None) return l;  // 하나도 놓지 못했으면 다른 창은 그대로 둔다
        const pc::Done r = place(right, "right", t);
        if (r.fail != pc::Failure::None) return {r.fail, "왼쪽 창만 놓았어. 오른쪽 창은 " + r.detail};
        base->run(pc::Action::Focus, right); base->run(pc::Action::Focus, t);  // 가려져 있던 창을 보이게 한다. 놓은 자리는 이미 확인했으므로 Windows 가 막아도 실패가 아니다
        return {pc::Failure::None, "왼쪽: " + l.detail + " 오른쪽: " + r.detail};
    }
};

}  // namespace pairs
