// Windowsの音量ミキサーと同じ仕組みで、指定したアプリの音量を変える
#pragma once
#include <QString>
#include <QStringList>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>

template<typename T> class ComPtrLite {
public:
	ComPtrLite() = default;
	ComPtrLite(const ComPtrLite &) = delete;
	ComPtrLite &operator=(const ComPtrLite &) = delete;
	~ComPtrLite()
	{
		if (p)
			p->Release();
	}
	T *operator->() const { return p; }
	void **out() { return reinterpret_cast<void **>(&p); }
	T **addr() { return &p; }

private:
	T *p = nullptr;
};

static QString processName(DWORD pid)
{
	HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!process)
		return {};
	wchar_t path[1024];
	DWORD size = 1024;
	const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
	CloseHandle(process);
	return ok ? QString::fromWCharArray(path, static_cast<int>(size)).section('\\', -1) : QString();
}

// 名前に apps のどれかを含むアプリの音量を percent(0~100)にし、変更できたアプリ名を返す
static QStringList setAppVolume(const QStringList &apps, int percent)
{
	QStringList changed;
	const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	{
		ComPtrLite<IMMDeviceEnumerator> enumerator;
		ComPtrLite<IMMDeviceCollection> devices;
		UINT deviceCount = 0;
		if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
					       __uuidof(IMMDeviceEnumerator), enumerator.out())) &&
		    SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, devices.addr())))
			devices->GetCount(&deviceCount);

		for (UINT d = 0; d < deviceCount; d++) {
			ComPtrLite<IMMDevice> device;
			ComPtrLite<IAudioSessionManager2> manager;
			ComPtrLite<IAudioSessionEnumerator> sessions;
			int sessionCount = 0;
			if (FAILED(devices->Item(d, device.addr())) ||
			    FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
						    manager.out())) ||
			    FAILED(manager->GetSessionEnumerator(sessions.addr())) ||
			    FAILED(sessions->GetCount(&sessionCount)))
				continue;

			for (int i = 0; i < sessionCount; i++) {
				ComPtrLite<IAudioSessionControl> control;
				ComPtrLite<IAudioSessionControl2> control2;
				ComPtrLite<ISimpleAudioVolume> simple;
				DWORD pid = 0;
				if (FAILED(sessions->GetSession(i, control.addr())) ||
				    FAILED(control->QueryInterface(__uuidof(IAudioSessionControl2), control2.out())) ||
				    FAILED(control2->GetProcessId(&pid)) || pid == 0)
					continue;
				const QString name = processName(pid);
				bool match = false;
				for (const QString &app : apps)
					match = match || name.contains(app, Qt::CaseInsensitive);
				if (!match ||
				    FAILED(control->QueryInterface(__uuidof(ISimpleAudioVolume), simple.out())) ||
				    FAILED(simple->SetMasterVolume(static_cast<float>(percent) / 100.0f, nullptr)))
					continue;
				if (!changed.contains(name))
					changed << name;
			}
		}
	}
	if (SUCCEEDED(init))
		CoUninitialize();
	return changed;
}
#else
static QStringList setAppVolume(const QStringList &, int)
{
	return {};
}
#endif
