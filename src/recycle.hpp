#pragma once
// 파일이나 빈 폴더 하나를 휴지통으로 보낸다(Issue #175 바퀴 2). 휴지통에 넣을 수 없는 것은 지우지 않고 그만둔다.
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <thread>

namespace files {

// 지우기 직전에 셸이 "휴지통으로 간다"고 하지 않으면 멈춘다. 휴지통을 끈 드라이브, 너무 큰 파일, 네트워크의 것은 셸이 묻지 않고 영구 삭제하기 때문이다
struct OnlyToBin : IFileOperationProgressSink {
    bool refused = false, binned = false;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        if (id != IID_IUnknown && id != IID_IFileOperationProgressSink) { *out = nullptr; return E_NOINTERFACE; }
        *out = this; return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }  // 부른 쪽의 스택에 있고 셸보다 오래 산다
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem*) override { if (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE) return S_OK; refused = true; return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem*, HRESULT hr, IShellItem* now) override { binned = SUCCEEDED(hr) && now; return S_OK; }  // now: 휴지통에 생긴 것
    HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return E_ABORT; }
    HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }
};

enum class Binned { Yes, Refused, Failed };  // Refused: 휴지통에 넣을 수 없는 것이라 그대로 뒀다
inline Binned recycleBin(const std::wstring& path) {
    Binned out = Binned::Failed;
    std::thread([&] {  // IFileOperation 은 STA 에서만 돈다. 부른 쪽 스레드의 COM 상태를 건드리지 않게 새 스레드에서 한다
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) return;
        IFileOperation* op = nullptr; IShellItem* item = nullptr; OnlyToBin sink; DWORD cookie = 0;
        if (SUCCEEDED(CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&op))) && SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) &&
            SUCCEEDED(op->SetOperationFlags(FOF_ALLOWUNDO | FOF_NO_UI | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE)) && SUCCEEDED(op->Advise(&sink, &cookie))) {
            BOOL aborted = FALSE;
            const bool done = SUCCEEDED(op->DeleteItem(item, nullptr)) && SUCCEEDED(op->PerformOperations()) && SUCCEEDED(op->GetAnyOperationsAborted(&aborted)) && !aborted;
            op->Unadvise(cookie);
            out = sink.refused ? Binned::Refused : done && sink.binned ? Binned::Yes : Binned::Failed;
        }
        if (item) item->Release();
        if (op) op->Release();
        CoUninitialize();
    }).join();
    return out;
}

}  // namespace files
