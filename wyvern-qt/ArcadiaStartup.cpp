// SPDX-FileCopyrightText: 2026 Wyvern contributors
// SPDX-License-Identifier: GPL-3.0+

#include "ArcadiaStartup.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include "ArcadiaRenderer.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QThreadPool>
#include <QtCore/QTimer>
#include <QtGui/QKeyEvent>
#include <QtGui/QPainter>
#include <QtGui/QRasterWindow>

#include <algorithm>
#include <atomic>
#include <bit>
#include <condition_variable>
#include <cstddef>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "xinput9_1_0.lib")
#endif

namespace ArcadiaStartup
{
	namespace
	{
		namespace fs = std::filesystem;
		using Microsoft::WRL::ComPtr;
		constexpr int Width = 1280;
		constexpr int Height = 720;
		constexpr int Rate = 48000;
		constexpr int Channels = 2;

		struct Clip
		{
			fs::path file;
			int seconds;
		};

		struct Request
		{
			Sequence sequence{};
			std::vector<Clip> clips;
			fs::path log;
			HWND cover = nullptr;

			void trace(const char* event) const
			{
				if (log.empty())
					return;
				std::ofstream out(log, std::ios::app);
				out.imbue(std::locale::classic());
				out << GetTickCount64() << ' ' << event << ' ' << GetCurrentProcessId() << '\n';
			}
		};

		Request pending;
		std::atomic_bool playing{false};

		// Load the Windows media components on demand. A system without Media
		// Foundation can still start the game, including on Windows N.
		struct Decoder
		{
			HMODULE platform = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
			HMODULE readers = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);

			template <typename T>
			static T resolve(HMODULE module, const char* name)
			{
				return module ? std::bit_cast<T>(GetProcAddress(module, name)) : nullptr;
			}

			decltype(&MFStartup) pMFStartup = resolve<decltype(pMFStartup)>(platform, "MFStartup");
			decltype(&MFShutdown) pMFShutdown = resolve<decltype(pMFShutdown)>(platform, "MFShutdown");
			decltype(&MFCreateAttributes) pMFCreateAttributes = resolve<decltype(pMFCreateAttributes)>(platform, "MFCreateAttributes");
			decltype(&MFCreateMediaType) pMFCreateMediaType = resolve<decltype(pMFCreateMediaType)>(platform, "MFCreateMediaType");
			decltype(&MFCreateSourceReaderFromURL) pMFCreateSourceReaderFromURL = resolve<decltype(pMFCreateSourceReaderFromURL)>(readers, "MFCreateSourceReaderFromURL");
			bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
			bool ready = com && pMFStartup && pMFShutdown && pMFCreateAttributes && pMFCreateMediaType &&
			             pMFCreateSourceReaderFromURL && SUCCEEDED(pMFStartup(MF_VERSION, MFSTARTUP_FULL));

			~Decoder()
			{
				if (ready)
					pMFShutdown();
				if (com)
					CoUninitialize();
				if (readers)
					FreeLibrary(readers);
				if (platform)
					FreeLibrary(platform);
			}

			bool open(const fs::path& path, bool video, IMFSourceReader** reader)
			{
				const DWORD stream = video ? MF_SOURCE_READER_FIRST_VIDEO_STREAM : MF_SOURCE_READER_FIRST_AUDIO_STREAM;
				ComPtr<IMFAttributes> attrs;
				ComPtr<IMFMediaType> type;
				if (!ready || FAILED(pMFCreateAttributes(&attrs, 1)) ||
					(video && FAILED(attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE))) ||
					FAILED(pMFCreateSourceReaderFromURL(path.c_str(), attrs.Get(), reader)) ||
					FAILED((*reader)->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS, FALSE)) ||
					FAILED((*reader)->SetStreamSelection(stream, TRUE)) || FAILED(pMFCreateMediaType(&type)) ||
					FAILED(type->SetGUID(MF_MT_MAJOR_TYPE, video ? MFMediaType_Video : MFMediaType_Audio)) ||
					FAILED(type->SetGUID(MF_MT_SUBTYPE, video ? MFVideoFormat_RGB32 : MFAudioFormat_PCM)) ||
					FAILED((*reader)->SetCurrentMediaType(stream, nullptr, type.Get())))
					return false;
				return compatible(*reader, stream);
			}

			static bool compatible(IMFSourceReader* reader, DWORD stream)
			{
				const bool video = stream == DWORD(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
				ComPtr<IMFMediaType> type;
				GUID format{};
				if (FAILED(reader->GetCurrentMediaType(stream, &type)) || FAILED(type->GetGUID(MF_MT_SUBTYPE, &format)))
					return false;
				if (video)
				{
					UINT64 size = 0;
					return format == MFVideoFormat_RGB32 && SUCCEEDED(type->GetUINT64(MF_MT_FRAME_SIZE, &size)) &&
					       size == ((UINT64(Width) << 32) | Height);
				}
				UINT32 channels = 0, rate = 0, bits = 0;
				return format == MFAudioFormat_PCM &&
				       SUCCEEDED(type->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels)) && channels == Channels &&
				       SUCCEEDED(type->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &rate)) && rate == Rate &&
				       SUCCEEDED(type->GetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, &bits)) && bits == 16;
			}

			static bool read(IMFSourceReader* reader, DWORD stream, IMFMediaBuffer** buffer)
			{
				for (int i = 0; i < 32; ++i)
				{
					ComPtr<IMFSample> sample;
					DWORD flags = 0;
					if (FAILED(reader->ReadSample(stream, 0, nullptr, &flags, nullptr, &sample)) ||
						(flags & MF_SOURCE_READERF_ERROR) ||
						((flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) && !compatible(reader, stream)))
						return false;
					if (sample)
						return SUCCEEDED(sample->ConvertToContiguousBuffer(buffer));
					if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
						return false;
				}
				return false;
			}
		};

		// Only the decoder worker touches the readers. It publishes the complete
		// soundtrack before the first frame and stays at most five frames ahead.
		struct Stream
		{
			std::mutex mutex;
			std::condition_variable space;
			std::deque<QImage> frames;
			std::vector<short> pcm;
			std::atomic_bool failed{false};
			std::atomic_bool cancelled{false};

			bool audio(IMFSourceReader* reader, int seconds, int volume)
			{
				const size_t limit = pcm.size() + seconds * Rate * Channels;
				pcm.reserve(limit);
				while (pcm.size() < limit && !cancelled)
				{
					ComPtr<IMFMediaBuffer> buffer;
					if (!Decoder::read(reader, MF_SOURCE_READER_FIRST_AUDIO_STREAM, &buffer))
						return false;
					BYTE* bytes = nullptr;
					DWORD length = 0;
					if (FAILED(buffer->Lock(&bytes, nullptr, &length)))
						return false;
					const size_t count = std::min(limit - pcm.size(), length / sizeof(short));
					const short* samples = reinterpret_cast<const short*>(bytes);
					for (size_t i = 0; i < count; ++i)
						pcm.push_back(static_cast<short>(samples[i] * volume / 100));
					buffer->Unlock();
					if (!count)
						return false;
				}
				return !cancelled;
			}

			bool frame(IMFSourceReader* reader)
			{
				ComPtr<IMFMediaBuffer> buffer;
				if (!Decoder::read(reader, MF_SOURCE_READER_FIRST_VIDEO_STREAM, &buffer))
					return false;
				QImage image(Width, Height, QImage::Format_RGB32);
				if (image.isNull())
					return false;

				// Lock2D gives the top scanline even for bottom-up RGB buffers.
				ComPtr<IMF2DBuffer> plane;
				BYTE* row = nullptr;
				LONG pitch = 0;
				if (SUCCEEDED(buffer.As(&plane)) && SUCCEEDED(plane->Lock2D(&row, &pitch)))
				{
					const bool valid = pitch >= Width * 4 || pitch <= -Width * 4;
					if (valid)
					{
						for (int y = 0; y < Height; ++y)
							std::memcpy(image.scanLine(y), row + y * static_cast<std::ptrdiff_t>(pitch), Width * 4);
					}
					plane->Unlock2D();
					if (!valid)
						return false;
				}
				else
				{
					DWORD bytes = 0;
					if (FAILED(buffer->Lock(&row, nullptr, &bytes)))
						return false;
					const bool valid = bytes == Width * Height * 4;
					if (valid)
					{
						ComPtr<IMFMediaType> format;
						UINT32 stride = 0;
						if (SUCCEEDED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &format)))
							format->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride);
						const bool bottom_up = static_cast<LONG>(stride) < 0;
						for (int y = 0; y < Height; ++y)
							std::memcpy(image.scanLine(bottom_up ? Height - 1 - y : y), row + y * Width * 4, Width * 4);
					}
					buffer->Unlock();
					if (!valid)
						return false;
				}
				return publish(std::move(image));
			}

			bool publish(QImage image)
			{
				std::unique_lock lock(mutex);
				space.wait(lock, [this] { return cancelled || frames.size() < 5; });
				if (cancelled)
					return false;
				frames.push_back(std::move(image));
				return true;
			}

			bool decode(const std::vector<Clip>& clips, int volume)
			{
				Decoder decoder;
				std::vector<ComPtr<IMFSourceReader>> video(clips.size());
				for (size_t i = 0; i < clips.size() && !cancelled; ++i)
				{
					ComPtr<IMFSourceReader> sound;
					if (!decoder.open(clips[i].file, false, &sound) || !audio(sound.Get(), clips[i].seconds, volume))
						return false;
				}
				// Needs proper testing on real games. Keep the surface, soundtrack and skip gate on the existing clock.
				arcadia_intro::Renderer renderer;
				if (!cancelled && !clips.empty() && clips.front().seconds == PowerOnSeconds &&
					renderer.start(clips.front().file, arcadia_intro::PowerOn,
						clips.size() == 2 ? &arcadia_intro::Wyvern : nullptr))
				{
					const int count = (clips.size() == 2 ? PowerOnSeconds + ConsoleSeconds : PowerOnSeconds) * FramesPerSecond;
					for (int f = 0; f < count && !cancelled; ++f)
					{
						QImage image(Width, Height, QImage::Format_RGB32);
						if (image.isNull() || !renderer.draw(f, image.bits(), true) || !publish(std::move(image)))
							return false;
					}
					return true;
				}
				for (size_t i = 0; i < clips.size() && !cancelled; ++i)
					if (!decoder.open(clips[i].file, true, &video[i]))
						return false;
				for (size_t i = 0; i < clips.size(); ++i)
					for (int f = 0; f < clips[i].seconds * FramesPerSecond; ++f)
						if (cancelled || !frame(video[i].Get()))
							return false;
				return true;
			}

			void stop()
			{
				{
					std::lock_guard lock(mutex);
					cancelled = true;
				}
				space.notify_one();
			}
		};

		struct Audio
		{
			HWAVEOUT device = nullptr;
			WAVEHDR buffer{};

			bool play(std::vector<short>& pcm)
			{
				WAVEFORMATEX format{WAVE_FORMAT_PCM, Channels, Rate, Rate * 4, 4, 16, 0};
				buffer.lpData = reinterpret_cast<char*>(pcm.data());
				buffer.dwBufferLength = static_cast<DWORD>(pcm.size() * sizeof(short));
				return waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR &&
				       waveOutPrepareHeader(device, &buffer, sizeof(buffer)) == MMSYSERR_NOERROR &&
				       waveOutWrite(device, &buffer, sizeof(buffer)) == MMSYSERR_NOERROR;
			}

			void close()
			{
				if (!device)
					return;
				waveOutReset(device);
				waveOutUnprepareHeader(device, &buffer, sizeof(buffer));
				waveOutClose(device);
				device = nullptr;
			}

			~Audio() { close(); }
		};

		class Player;
		Player* current = nullptr;

		// A raster child of the live game surface. The host owns fullscreen,
		// focus, the swap chain and close handling throughout the handoff.
		class Player final : public QRasterWindow
		{
		public:
			Player(QWindow* surface, Request request, int volume)
				: QRasterWindow(surface)
				, m_request(std::move(request))
				, m_volume(std::clamp(volume, 0, 100))
			{
				current = this;
				playing = true;
				m_request.trace("boot-start");
				setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
				setCursor(Qt::BlankCursor);
				resize(surface->size());
				qApp->installEventFilter(this);
				show();
				QThreadPool::globalInstance()->start([stream = m_stream, clips = m_request.clips, gain = m_volume] {
					stream->failed = !stream->decode(clips, gain);
				});
				connect(&m_timer, &QTimer::timeout, this, [this] { tick(); });
				m_timer.setTimerType(Qt::PreciseTimer);
				m_timer.start(5);
			}

			~Player() override
			{
				if (current == this)
					finish(false);
			}

			std::function<void()> resume;

			void finish(bool complete)
			{
				m_timer.stop();
				if (qApp)
					qApp->removeEventFilter(this);
				m_stream->stop();
				m_audio.close();
				current = nullptr;
				playing = false;
				if (complete)
				{
					m_request.trace("controls-released");
					hide();
					deleteLater();
					m_request.trace("game-ready");
				}
				// Destruction during a renderer change also releases the gate.
				// The host checks the original boot is still alive before running.
				if (resume)
				{
					auto callback = std::move(resume);
					callback();
				}
			}

		protected:
			bool eventFilter(QObject* watched, QEvent* event) override
			{
				if (watched == parent() && event->type() == QEvent::Resize)
					resize(parent()->size());
				if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease ||
					event->type() == QEvent::ShortcutOverride)
				{
					auto* key = static_cast<QKeyEvent*>(event);
					if (key->key() == Qt::Key_F4 && key->modifiers().testFlag(Qt::AltModifier))
						return false;
					if (watched == parent() || watched == this)
					{
						key->accept();
						return true;
					}
				}
				return false;
			}

			void paintEvent(QPaintEvent*) override
			{
				QPainter painter(this);
				painter.fillRect(0, 0, width(), height(), Qt::black);
				if (!m_frame.isNull())
				{
					QRect dest(QPoint(), m_frame.size().scaled(size(), Qt::KeepAspectRatio));
					dest.moveCenter(QRect(QPoint(), size()).center());
					painter.setRenderHint(QPainter::SmoothPixmapTransform);
					painter.drawImage(dest, m_frame);
				}
			}

		private:
			bool skipPressed(ULONGLONG now)
			{
				DWORD pid = 0;
				GetWindowThreadProcessId(GetForegroundWindow(), &pid);
				bool skip = (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0;
				bool held = skip || ((GetAsyncKeyState(VK_RETURN) | GetAsyncKeyState(VK_SPACE)) & 0x8000);
				for (DWORD index = 0; index < XUSER_MAX_COUNT; ++index)
				{
					XINPUT_STATE pad{};
					if (XInputGetState(index, &pad) == ERROR_SUCCESS)
					{
						skip |= (pad.Gamepad.wButtons & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_START)) != 0;
						held |= pad.Gamepad.wButtons != 0;
					}
				}
				return m_controls.poll(now, pid == GetCurrentProcessId(), skip, held);
			}

			void tick()
			{
				const auto now = GetTickCount64();
				const bool skip = skipPressed(now);
				const auto elapsed = m_start ? now - m_start : 0;
				const bool failed = m_stream->failed || (!m_start && now - m_entered > 5000);
				if (!m_ending && (failed || skip || elapsed >= m_request.sequence.lengthMs()))
				{
					m_request.trace(failed ? "decoder-failed" : skip ? "skip-pressed" :
																	   "film-ended");
					m_stream->stop();
					m_audio.close();
					m_request.trace("audio-closed");
					m_ending = true;
					m_frame = {};
					update();
				}
				if (m_ending)
				{
					if (m_controls.released(now))
						finish(true);
					return;
				}
				if (!m_start && (!isExposed() || (m_request.cover && IsWindowVisible(m_request.cover) && now - m_entered < 3800)))
					return;

				// Drop late frames, never stretch the movie or restart audio at the cut.
				QImage next;
				{
					std::lock_guard lock(m_stream->mutex);
					if (!m_start && m_stream->frames.size() < 2)
						return;
					while (m_next <= Sequence::frameAt(elapsed) && !m_stream->frames.empty())
					{
						next = std::move(m_stream->frames.front());
						m_stream->frames.pop_front();
						++m_next;
					}
				}
				if (next.isNull())
					return;
				m_stream->space.notify_one();
				m_frame = std::move(next);
				update();
				if (!m_start)
				{
					if (m_volume && !m_audio.play(m_stream->pcm))
						m_request.trace("audio-unavailable");
					m_start = GetTickCount64();
					m_request.trace("film-start");
				}
			}

			Request m_request;
			int m_volume;
			ULONGLONG m_next = 0, m_start = 0, m_entered = GetTickCount64();
			bool m_ending = false;
			Controls m_controls;
			std::shared_ptr<Stream> m_stream = std::make_shared<Stream>();
			Audio m_audio;
			QImage m_frame;
			QTimer m_timer;
		};
	} // namespace

	void Prepare(Launch launch, const std::string& logs)
	{
		pending = {};
		std::error_code error;
		const auto console = fs::path(QCoreApplication::applicationDirPath().toStdWString()) / "data" / "wyvern.mp4";
		const bool has_power_on = launch.delegated && fs::is_regular_file(launch.power_on, error);
		pending.sequence = Sequence::select(launch.delegated, has_power_on, fs::is_regular_file(console, error));
		if (pending.sequence.power_on)
		{
			pending.clips.push_back({launch.power_on, PowerOnSeconds});
			pending.cover = reinterpret_cast<HWND>(launch.cover);
		}
		if (pending.sequence.console)
			pending.clips.push_back({console, ConsoleSeconds});
		if (!logs.empty())
			pending.log = fs::path(QString::fromStdString(logs).toStdWString()) / "startup.log";
	}

	bool Start(QWindow* surface, int volume)
	{
		if (pending.clips.empty() || current)
			return false;
		new Player(surface, std::exchange(pending, {}), volume);
		return true;
	}

	bool IsPlaying()
	{
		return playing.load();
	}

	void WhenFinished(std::function<void()> resume)
	{
		if (current)
			current->resume = std::move(resume);
		else
			resume();
	}

	void Cancel()
	{
		pending = {};
		if (Player* player = current)
		{
			player->resume = {};
			player->finish(false);
			player->hide();
			player->deleteLater();
		}
	}
} // namespace ArcadiaStartup
