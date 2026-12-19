#pragma once
// 우리가 연 탭 하나를 다루는 손(PR #145 e6ec4f2 의 tools/anysite/run.hpp 에서 See 와 Eyes 만 가져옴). 걸음마다 모델에 묻는 Runner 는 가져오지 않는다.
#include "site.hpp"

namespace site {

enum class See { Ok, Wait, Away, Hidden, Lost };  // Wait: 아직 문서가 없음. Away: 사용자가 다른 탭을 봄. Hidden: 창이 완전히 가려짐. Lost: 우리 탭이 없음
struct Eyes {  // 우리가 연 탭 하나만 안다. node 는 마지막 read 의 자리이고, 그사이 달라졌으면 하지 않는다
    virtual ~Eyes() = default;
    virtual bool open(const std::string& url) = 0;   // 새 탭을 열고 그 탭을 기억한다
    virtual See where(std::string& url) = 0;         // 우리 탭의 주소만. 화면 글은 읽지 않는다
    virtual See read(Page& p) = 0;
    virtual bool press(size_t node, bool again) = 0; // again: 다른 방법으로 한 번 더
    virtual bool write(size_t node, const std::string& text) = 0;
    virtual bool enter(size_t node) = 0;
    virtual bool choose(size_t node, const std::string& value) = 0;
    virtual bool back() = 0;
    virtual void scroll(size_t node) = 0;            // 아래쪽을 불러오게 한다
    virtual std::string playing() = 0;               // 지금 브라우저가 재생 중인 것의 제목. 없으면 빈 글
    virtual long long ms() = 0;
    virtual void nap(int ms) = 0;
};

}  // namespace site
