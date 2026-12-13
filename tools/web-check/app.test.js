// 대화 답 한 건이 화면에 어떤 줄로 그려지는가(web/app.js chatLines). 창 없이 node --test tools/web-check/app.test.js 로 돈다.
const test = require("node:test");
const assert = require("node:assert");
const { chatLines } = require("../../web/app.js");

const kinds = (j) => chatLines(j, "스즈").map((l) => l[0]);

test("대사 없이 작업만 온 정상 답은 실패 줄 없이 안내만 그린다(PR #123 R2-1)", () => {
  assert.deepStrictEqual(chatLines({ ok: true, reply: "", notice: "작업 완료: 창 전면화" }, "스즈"), [["result", "시스템 안내", "작업 완료: 창 전면화"]]);
  assert.deepStrictEqual(kinds({ ok: true, reply: "", notice: "승인 대기", task: { id: 1 } }), ["result"]);
});

test("대사가 있는 답, 시스템 안내, 실패는 전과 같다", () => {
  assert.deepStrictEqual(chatLines({ ok: true, reply: "응", scene: "끄덕" }, "스즈"), [["assistant", "스즈", "응", "끄덕"]]);
  assert.deepStrictEqual(kinds({ ok: true, system: true, reply: "안내" }), ["result"]);
  assert.deepStrictEqual(chatLines({ ok: false, error: "연결 안 됨" }, "스즈"), [["result failed", "실패", "연결 안 됨"]]);
  assert.deepStrictEqual(kinds({ ok: false }), ["result failed"]);
  assert.deepStrictEqual(kinds({ ok: true, reply: "응", notice: "기억함" }), ["assistant", "result"]);
});
