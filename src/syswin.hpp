#pragma once
// sysctl.hpp 의 실제 장치(Issue #131 ②). Windows 기본 기능만 쓴다(내려받기 없음).
// 소리: Core Audio 기본 출력 장치. 밝기: WMI ROOT\WMI(내장 화면만, 외부 화면은 지원 안 함). 미디어: SMTC 지금 세션.
// 배터리: GetSystemPowerStatus. 남은 공간: 고정 드라이브의 GetDiskFreeSpaceExW.
// 장치가 없거나 읽기에 실패하면 "없음"(-1·빈 값)을 돌려 실행기가 대상 없음·지원 안 함으로 끝낸다.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <endpointvolume.h>
#include <mmdeviceapi.h>
#include <wbemidl.h>
#include <thread>
#include "smtc.hpp"
#include "sysctl.hpp"

namespace syswin {

// 새 MTA 스레드에서 f 를 부른다. 부르는 스레드의 COM 상태(UI 스레드의 STA)와 섞이지 않게 한다. 예외는 fallback 으로 바꾼다.
template <class R, class F> R inMta(F f, R fallback) {
    R out = fallback;
    std::thread th([&] {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        try { out = f(); } catch (...) { out = fallback; }
        CoUninitialize();
    });
    th.join();
    return out;
}

template <class T> struct Com {  // 작은 COM 포인터
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** put() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

struct WinDevices : sysctl::Devices {
    template <class R, class F> static R audio(F f, R fallback) {
        return inMta<R>([&]() -> R {
            Com<IMMDeviceEnumerator> en;
            if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(en.put())))) return fallback;
            Com<IMMDevice> dev;
            if (FAILED(en->GetDefaultAudioEndpoint(eRender, eConsole, dev.put()))) return fallback;
            Com<IAudioEndpointVolume> vol;
            if (FAILED(dev->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(vol.put())))) return fallback;
            return f(vol.p);
        }, fallback);
    }
    int volume() override {
        return audio<int>([](IAudioEndpointVolume* v) { float s = 0; return SUCCEEDED(v->GetMasterVolumeLevelScalar(&s)) ? static_cast<int>(s * 100.0f + 0.5f) : -1; }, -1);
    }
    bool setVolume(int n) override {
        return audio<bool>([n](IAudioEndpointVolume* v) { return SUCCEEDED(v->SetMasterVolumeLevelScalar(static_cast<float>(sysctl::clamp100(n)) / 100.0f, nullptr)); }, false);
    }
    int muted() override {
        return audio<int>([](IAudioEndpointVolume* v) { BOOL m = FALSE; return SUCCEEDED(v->GetMute(&m)) ? (m ? 1 : 0) : -1; }, -1);
    }
    bool setMuted(bool on) override {
        return audio<bool>([on](IAudioEndpointVolume* v) { return SUCCEEDED(v->SetMute(on ? TRUE : FALSE, nullptr)); }, false);
    }

    // WMI ROOT\WMI 에 붙어 f(서비스)를 부른다
    template <class R, class F> static R wmi(F f, R fallback) {
        return inMta<R>([&]() -> R {
            Com<IWbemLocator> loc;
            if (FAILED(CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator, reinterpret_cast<void**>(loc.put())))) return fallback;
            Com<IWbemServices> svc;
            BSTR ns = SysAllocString(L"ROOT\\WMI");
            const HRESULT hr = loc->ConnectServer(ns, nullptr, nullptr, nullptr, 0, nullptr, nullptr, svc.put());
            SysFreeString(ns);
            if (FAILED(hr)) return fallback;
            if (FAILED(CoSetProxyBlanket(svc.p, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE))) return fallback;
            return f(svc.p);
        }, fallback);
    }
    // 첫 결과 하나를 f 에 넘긴다
    template <class R, class F> static R first(IWbemServices* s, const wchar_t* query, F f, R fallback) {
        BSTR lang = SysAllocString(L"WQL"), q = SysAllocString(query);
        Com<IEnumWbemClassObject> en;
        const HRESULT hr = s->ExecQuery(lang, q, WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, en.put());
        SysFreeString(lang); SysFreeString(q);
        if (FAILED(hr)) return fallback;
        Com<IWbemClassObject> obj; ULONG got = 0;
        if (FAILED(en->Next(5000, 1, obj.put(), &got)) || got == 0) return fallback;
        return f(obj.p);
    }
    int brightness() override {
        return wmi<int>([](IWbemServices* s) {
            return first<int>(s, L"SELECT CurrentBrightness FROM WmiMonitorBrightness WHERE Active=TRUE", [](IWbemClassObject* o) {
                VARIANT v; VariantInit(&v);
                int out = -1;
                if (SUCCEEDED(o->Get(L"CurrentBrightness", 0, &v, nullptr, nullptr)) && (v.vt == VT_UI1 || v.vt == VT_I4)) out = v.vt == VT_UI1 ? v.bVal : v.lVal;
                VariantClear(&v);
                return out;
            }, -1);
        }, -1);
    }
    bool setBrightness(int n) override {
        return wmi<bool>([n](IWbemServices* s) {
            return first<bool>(s, L"SELECT * FROM WmiMonitorBrightnessMethods WHERE Active=TRUE", [&](IWbemClassObject* o) {
                VARIANT path; VariantInit(&path);
                if (FAILED(o->Get(L"__PATH", 0, &path, nullptr, nullptr)) || path.vt != VT_BSTR) { VariantClear(&path); return false; }
                Com<IWbemClassObject> cls, inDef, in;
                BSTR clsName = SysAllocString(L"WmiMonitorBrightnessMethods"), method = SysAllocString(L"WmiSetBrightness");
                bool ok = SUCCEEDED(s->GetObject(clsName, 0, nullptr, cls.put(), nullptr)) && SUCCEEDED(cls->GetMethod(method, 0, inDef.put(), nullptr)) &&
                          SUCCEEDED(inDef->SpawnInstance(0, in.put()));
                if (ok) {
                    VARIANT t; VariantInit(&t); t.vt = VT_I4; t.lVal = 0;
                    VARIANT b; VariantInit(&b); b.vt = VT_UI1; b.bVal = static_cast<BYTE>(sysctl::clamp100(n));
                    ok = SUCCEEDED(in->Put(L"Timeout", 0, &t, 0)) && SUCCEEDED(in->Put(L"Brightness", 0, &b, 0)) &&
                         SUCCEEDED(s->ExecMethod(path.bstrVal, method, 0, nullptr, in.p, nullptr, nullptr));
                }
                SysFreeString(clsName); SysFreeString(method); VariantClear(&path);
                return ok;
            }, false);
        }, false);
    }

    sysctl::Media media() override {
        return inMta<sysctl::Media>([] { sysctl::Media m; smtc::read(m.session, m.playing, m.track); return m; }, sysctl::Media{});
    }
    bool mediaSend(pc::Action a) override {
        return inMta<bool>([a] { return smtc::send(a == pc::Action::MediaToggle ? 0 : a == pc::Action::MediaNext ? 1 : 2); }, false);
    }

    sysctl::Battery battery() override {
        SYSTEM_POWER_STATUS p{};
        sysctl::Battery b;
        if (!GetSystemPowerStatus(&p) || p.BatteryFlag == 128 || p.BatteryFlag == 255) return b;  // 128 배터리 없음, 255 알 수 없음
        b.present = true;
        b.charging = (p.BatteryFlag & 8) != 0;
        b.plugged = p.ACLineStatus == 1;
        b.percent = p.BatteryLifePercent <= 100 ? p.BatteryLifePercent : -1;
        return b;
    }
    std::vector<sysctl::Drive> drives() override {
        std::vector<sysctl::Drive> out;
        wchar_t buf[256]{};
        const DWORD n = GetLogicalDriveStringsW(255, buf);
        for (const wchar_t* d = buf; n && n < 256 && *d; d += wcslen(d) + 1) {
            if (GetDriveTypeW(d) != DRIVE_FIXED) continue;
            ULARGE_INTEGER freeToMe{}, total{};
            if (!GetDiskFreeSpaceExW(d, &freeToMe, &total, nullptr)) continue;
            out.push_back({std::string(1, static_cast<char>(d[0])) + ":", freeToMe.QuadPart, total.QuadPart});
        }
        return out;
    }
    void wait(int ms) override { Sleep(static_cast<DWORD>(ms)); }
};

}  // namespace syswin
