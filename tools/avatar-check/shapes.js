// 아바타 시험 그림(Issue #161)을 코드로 만든다. 캐릭터 그림이 아니라 도형이다.
// 쓰는 법: node tools/avatar-check/shapes.js <폴더> [한장]   → <폴더>/shapes/portrait.png 와 더 넣는 그림 8장
const fs = require("node:fs"), path = require("node:path"), zlib = require("node:zlib");
const W = 600, H = 1200, HEAD = { x: 0.5, y: 0.17, rx: 0.2, ry: 0.11 };
const table = Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1; return n >>> 0; });
const crc = (b) => { let c = 0xffffffff; for (const v of b) c = table[(c ^ v) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
const chunk = (type, data) => { const body = Buffer.concat([Buffer.from(type), data]), out = Buffer.alloc(body.length + 8); out.writeUInt32BE(data.length); body.copy(out, 4); out.writeUInt32BE(crc(body), body.length + 4); return out; };
function png(at) {  // at(x, y): 그 점의 [r, g, b, a]
  const raw = Buffer.alloc((W * 4 + 1) * H), head = Buffer.alloc(13); head.writeUInt32BE(W); head.writeUInt32BE(H, 4); head[8] = 8; head[9] = 6;
  for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) raw.set(at(x, y), y * (W * 4 + 1) + 1 + x * 4);
  return Buffer.concat([Buffer.from("89504e470d0a1a0a", "hex"), chunk("IHDR", head), chunk("IDAT", zlib.deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]);
}
const inOval = (x, y, cx, cy, rx, ry) => ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1;
// 같은 사람을 통째로 다시 그린 그림. 감은 눈, 벌린 입, 얼굴색만 다르다
function person({ skin = [240, 214, 196], shut = false, open = false } = {}) {
  const cx = W * HEAD.x, cy = H * HEAD.y, rx = W * HEAD.rx, ry = H * HEAD.ry;
  return (x, y) => {
    if (inOval(x, y, cx, cy, rx, ry)) {
      for (const side of [-1, 1]) if (inOval(x, y, cx + side * rx * 0.4, cy + ry * 0.22, rx * 0.16, shut ? ry * 0.03 : ry * 0.14)) return [40, 50, 70, 255];
      if (inOval(x, y, cx, cy + ry * 0.74, rx * 0.2, open ? ry * 0.13 : ry * 0.02)) return open ? [150, 40, 50, 255] : [120, 60, 60, 255];
      return y < cy - ry * 0.35 ? [60, 60, 80, 255] : [...skin, 255];
    }
    return y > cy + ry * 0.9 && y < H * 0.97 && Math.abs(x - cx) < rx * (0.7 + 0.6 * (y / H)) ? [90, 120, 110, 255] : [0, 0, 0, 0];
  };
}
const faces = { shy: [250, 170, 170], annoyed: [230, 150, 120], surprised: [250, 240, 200], concerned: [190, 210, 235], pleased: [255, 220, 150], tired: [190, 185, 200] };
const folder = path.join(process.argv[2] || ".", "shapes"), save = (name, look) => fs.writeFileSync(path.join(folder, name + ".png"), png(person(look)));
fs.mkdirSync(folder, { recursive: true });
fs.writeFileSync(path.join(folder, "portrait.json"), JSON.stringify({ head: { ...HEAD, cheek: 0.54 } }));
save("portrait");
if (process.argv[3] !== "한장") { save("mouth", { open: true }); save("eyes", { shut: true }); for (const [k, skin] of Object.entries(faces)) save("face-" + k, { skin }); }
console.log(folder);
