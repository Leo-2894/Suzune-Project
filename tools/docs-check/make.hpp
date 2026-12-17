#pragma once
// 시험용 문서를 만든다(Issue #139 순서 3). 내용은 부르는 쪽이 지어낸 글이고, 이 PC의 문서는 읽지 않는다. tests/docs_tests.cpp 와 tools/docs-check/main.cpp 가 쓴다.
#include <windows.h>
#include <msopc.h>
#include <shlwapi.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
#include <vector>
#include "../../src/files.hpp"
#pragma comment(lib, "ole32")
#pragma comment(lib, "shlwapi")

namespace makedoc {

inline std::string hex(const std::wstring& w) { std::string s; char b[8]; for (wchar_t c : w) { std::snprintf(b, sizeof b, "%04X", static_cast<unsigned>(c)); s += b; } return s; }

// 쪽마다 줄 목록. 빈 쪽은 그림(사각형)만 있는 쪽이다. 글꼴은 넣지 않고 글자 번호를 유니코드로 둔다. locked 면 알 수 없는 암호가 걸린 문서다
inline std::string pdf(const std::vector<std::vector<std::string>>& pages, bool locked = false) {
    const std::string map = "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapName /X def /CMapType 2 def 1 begincodespacerange <0000> <FFFF> endcodespacerange 1 beginbfrange <0000> <FFFF> <0000> endbfrange endcmap end end";
    auto stream = [](const std::string& s) { return "<< /Length " + std::to_string(s.size()) + " >>\nstream\n" + s + "\nendstream"; };
    std::vector<std::string> o = {"<< /Type /Catalog /Pages 2 0 R >>", "", "<< /Type /Font /Subtype /Type0 /BaseFont /MalgunGothic /Encoding /Identity-H /DescendantFonts [4 0 R] /ToUnicode 6 0 R >>",
                                  "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /MalgunGothic /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor 5 0 R /DW 1000 >>",
                                  "<< /Type /FontDescriptor /FontName /MalgunGothic /Flags 4 /FontBBox [0 -200 1000 900] /ItalicAngle 0 /Ascent 900 /Descent -200 /CapHeight 700 /StemV 80 >>", stream(map)};
    std::string kids;
    for (const auto& lines : pages) {
        std::string c = lines.empty() ? "0.5 g 72 72 300 500 re f" : "BT /F 11 Tf 60 780 Td 16 TL\n";
        for (const std::string& l : lines) c += "<" + hex(files::wide(l)) + "> Tj T*\n";
        if (!lines.empty()) c += "ET";
        o.push_back("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Resources << /Font << /F 3 0 R >> >> /Contents " + std::to_string(o.size() + 2) + " 0 R >>");
        kids += std::to_string(o.size()) + " 0 R ";
        o.push_back(stream(c));
    }
    o[1] = "<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages.size()) + " >>";
    const std::string junk(64, 'A');
    if (locked) o.push_back("<< /Filter /Standard /V 1 /R 2 /O <" + junk + "> /U <" + junk + "> /P -4 >>");
    std::string s = "%PDF-1.4\n", x;
    for (size_t i = 0; i < o.size(); ++i) { char b[24]; std::snprintf(b, sizeof b, "%010zu 00000 n \n", s.size()); x += b; s += std::to_string(i + 1) + " 0 obj\n" + o[i] + "\nendobj\n"; }
    const size_t at = s.size(); const std::string n = std::to_string(o.size() + 1);
    return s + "xref\n0 " + n + "\n0000000000 65535 f \n" + x + "trailer\n<< /Size " + n + " /Root 1 0 R" + (locked ? " /Encrypt " + std::to_string(o.size()) + " 0 R /ID [<00> <00>]" : "") + " >>\nstartxref\n" + std::to_string(at) + "\n%%EOF\n";
}

// body 는 <w:body> 안의 XML 이다
inline std::string docx(const std::string& body, const wchar_t* part = L"/word/document.xml") {
    using Microsoft::WRL::ComPtr;
    ComPtr<IOpcFactory> f; ComPtr<IOpcPackage> p; ComPtr<IOpcPartSet> set; ComPtr<IOpcPartUri> uri; ComPtr<IOpcPart> one; ComPtr<IStream> in, out;
    const std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\"><w:body>" + body + "</w:body></w:document>";
    if (FAILED(CoCreateInstance(__uuidof(OpcFactory), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f))) || FAILED(f->CreatePackage(&p)) || FAILED(p->GetPartSet(&set)) || FAILED(f->CreatePartUri(part, &uri)) ||
        FAILED(set->CreatePart(uri.Get(), L"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml", OPC_COMPRESSION_NORMAL, &one)) || FAILED(one->GetContentStream(&in)) ||
        FAILED(in->Write(xml.data(), static_cast<ULONG>(xml.size()), nullptr)) || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &out)) || FAILED(f->WritePackageToStream(p.Get(), OPC_WRITE_DEFAULT, out.Get()))) return {};
    STATSTG st{}; out->Stat(&st, STATFLAG_NONAME); out->Seek({}, STREAM_SEEK_SET, nullptr);
    std::string s(static_cast<size_t>(st.cbSize.QuadPart), '\0'); ULONG n = 0; out->Read(s.data(), static_cast<ULONG>(s.size()), &n); s.resize(n);
    return s;
}
inline std::string para(const std::string& t) { return "<w:p><w:r><w:t xml:space=\"preserve\">" + t + "</w:t></w:r></w:p>"; }
inline std::string row(const std::vector<std::string>& cells) { std::string s = "<w:tr>"; for (const auto& c : cells) s += "<w:tc>" + para(c) + "</w:tc>"; return s + "</w:tr>"; }

}  // namespace makedoc
