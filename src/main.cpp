// Main Menu Backgrounds
//
// The mod replaces the main menu's logo models (logo.nif, and logo01ae.nif
// which the Anniversary Edition shows instead) with a flat panel that faces the
// menu camera. That panel uses one texture (kTexturePath). While the main menu
// is open, this plugin decodes the images in Data\MainMenuBackgrounds, uploads
// each one to the GPU and points that texture at it, changing the picture every
// few seconds.

#include "Win32.h"

namespace
{
	namespace fs = std::filesystem;

	// Must match the texture path inside meshes\interface\logo\logo.nif and logo01ae.nif.
	constexpr const char* kTexturePath = R"(textures\interface\mainmenubackgrounds\background.dds)";

	// The panel in logo.nif is 32:9, wide enough for any screen. Each picture is
	// drawn into the middle part that the player's screen actually shows.
	constexpr double kPanelAspect = 32.0 / 9.0;

	constexpr std::wstring_view kExtensions[] = {
		L".png", L".jpg", L".jpeg", L".jpe", L".bmp", L".tif", L".tiff", L".gif",
		L".dds", L".webp", L".heic", L".heif", L".jxr", L".wdp", L".ico"
	};

	// DirectInput scan codes, which Skyrim's input events use, by key name.
	struct KeyName
	{
		std::wstring_view name;
		std::uint32_t     code;
	};
	constexpr KeyName kKeys[] = {
		{ L"1", 0x02 }, { L"2", 0x03 }, { L"3", 0x04 }, { L"4", 0x05 }, { L"5", 0x06 },
		{ L"6", 0x07 }, { L"7", 0x08 }, { L"8", 0x09 }, { L"9", 0x0A }, { L"0", 0x0B },
		{ L"minus", 0x0C }, { L"equals", 0x0D }, { L"backspace", 0x0E },
		{ L"q", 0x10 }, { L"w", 0x11 }, { L"e", 0x12 }, { L"r", 0x13 }, { L"t", 0x14 },
		{ L"y", 0x15 }, { L"u", 0x16 }, { L"i", 0x17 }, { L"o", 0x18 }, { L"p", 0x19 },
		{ L"leftbracket", 0x1A }, { L"rightbracket", 0x1B },
		{ L"a", 0x1E }, { L"s", 0x1F }, { L"d", 0x20 }, { L"f", 0x21 }, { L"g", 0x22 },
		{ L"h", 0x23 }, { L"j", 0x24 }, { L"k", 0x25 }, { L"l", 0x26 },
		{ L"semicolon", 0x27 }, { L"apostrophe", 0x28 }, { L"backslash", 0x2B },
		{ L"z", 0x2C }, { L"x", 0x2D }, { L"c", 0x2E }, { L"v", 0x2F }, { L"b", 0x30 },
		{ L"n", 0x31 }, { L"m", 0x32 }, { L"comma", 0x33 }, { L"period", 0x34 }, { L"slash", 0x35 },
		{ L"space", 0x39 },
		{ L"f1", 0x3B }, { L"f2", 0x3C }, { L"f3", 0x3D }, { L"f4", 0x3E }, { L"f5", 0x3F },
		{ L"f6", 0x40 }, { L"f7", 0x41 }, { L"f8", 0x42 }, { L"f9", 0x43 }, { L"f10", 0x44 },
		{ L"f11", 0x57 }, { L"f12", 0x58 },
		{ L"numpad7", 0x47 }, { L"numpad8", 0x48 }, { L"numpad9", 0x49 }, { L"numpad4", 0x4B },
		{ L"numpad5", 0x4C }, { L"numpad6", 0x4D }, { L"numpad1", 0x4F }, { L"numpad2", 0x50 },
		{ L"numpad3", 0x51 }, { L"numpad0", 0x52 },
		{ L"home", 0xC7 }, { L"up", 0xC8 }, { L"pageup", 0xC9 }, { L"left", 0xCB }, { L"right", 0xCD },
		{ L"end", 0xCF }, { L"down", 0xD0 }, { L"pagedown", 0xD1 }, { L"insert", 0xD2 }, { L"delete", 0xD3 },
	};
	constexpr std::uint32_t kDefaultSkipKey = 0x31;  // N, which the main menu doesn't use
	constexpr std::uint32_t kNoKey = 0;

	// Reads a key name ("N", "F5", "PageDown") or a DirectInput scan code ("49", "0x31").
	std::optional<std::uint32_t> ParseKey(std::wstring text)
	{
		std::erase_if(text, [](wchar_t c) { return c == L' ' || c == L'_' || c == L'-'; });
		std::ranges::transform(text, text.begin(), ::towlower);
		if (text.empty() || text == L"none" || text == L"off") {
			return kNoKey;
		}
		for (const auto& key : kKeys) {
			if (key.name == text) {
				return key.code;
			}
		}
		try {
			std::size_t used = 0;
			const auto  code = std::stoul(text, &used, 0);
			if (used == text.size() && code > 0 && code < 0x100) {
				return static_cast<std::uint32_t>(code);
			}
		} catch (...) {
		}
		return std::nullopt;
	}

	struct Settings
	{
		double        secondsPerImage{ 8.0 };
		bool          shuffle{ true };
		bool          subfolders{ true };
		win32::Fit    fit{ win32::Fit::Fit };
		std::wstring  folder{ L"MainMenuBackgrounds" };
		std::uint32_t maxHeight{ 2160 };
		std::uint32_t skipKey{ kDefaultSkipKey };

		void Load()
		{
			const auto game = win32::GameDirectory();
			const auto file = game + LR"(\Data\SKSE\Plugins\MainMenuBackgrounds.ini)";

			try {
				secondsPerImage = std::clamp(std::stod(win32::IniString(file, L"Slideshow", L"fSecondsPerImage", L"8")), 1.0, 3600.0);
			} catch (...) {
				secondsPerImage = 8.0;
			}
			auto order = win32::IniString(file, L"Slideshow", L"sOrder", L"shuffle");
			std::ranges::transform(order, order.begin(), ::towlower);
			shuffle = order != L"name";

			auto sub = win32::IniString(file, L"Slideshow", L"bIncludeSubfolders", L"1");
			std::ranges::transform(sub, sub.begin(), ::towlower);
			subfolders = !(sub == L"0" || sub == L"false" || sub == L"no" || sub == L"off");

			auto fitName = win32::IniString(file, L"Display", L"sFit", L"fit");
			std::ranges::transform(fitName, fitName.begin(), ::towlower);
			fit = fitName == L"fill" ? win32::Fit::Fill : fitName == L"stretch" ? win32::Fit::Stretch : win32::Fit::Fit;

			try {
				maxHeight = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::stoul(win32::IniString(file, L"Display", L"iMaxHeight", L"2160"))), 480, 4320);
			} catch (...) {
				maxHeight = 2160;
			}
			const auto keyText = win32::IniString(file, L"Controls", L"sSkipKey", L"N");
			if (const auto key = ParseKey(keyText)) {
				skipKey = *key;
			} else {
				skipKey = kDefaultSkipKey;
				std::string name(keyText.begin(), keyText.end());
				logger::warn("sSkipKey = {} is not a key name or scan code; using N", name);
			}

			folder = win32::IniString(file, L"Slideshow", L"sFolder", L"MainMenuBackgrounds");
			if (folder.empty()) {
				folder = L"MainMenuBackgrounds";
			}
		}

		[[nodiscard]] fs::path FolderPath() const
		{
			fs::path p(folder);
			return p.is_absolute() ? p : fs::path(win32::GameDirectory()) / L"Data" / p;
		}
	};

	Settings settings;

	bool IsImage(const fs::path& path)
	{
		auto ext = path.extension().wstring();
		std::ranges::transform(ext, ext.begin(), ::towlower);
		return std::ranges::find(kExtensions, ext) != std::end(kExtensions);
	}

	// Pictures in the folder, and in its subfolders when bIncludeSubfolders is on,
	// sorted by their path inside the folder (case-insensitive).
	std::vector<fs::path> FindImages(const fs::path& folder, bool subfolders)
	{
		std::vector<fs::path> images;
		std::error_code       ec;
		auto add = [&](const fs::directory_entry& entry) {
			std::error_code fileError;
			if (entry.is_regular_file(fileError) && IsImage(entry.path())) {
				images.push_back(entry.path());
			}
		};
		if (subfolders) {
			constexpr auto options = fs::directory_options::skip_permission_denied | fs::directory_options::follow_directory_symlink;
			for (fs::recursive_directory_iterator it(folder, options, ec), end; !ec && it != end; it.increment(ec)) {
				if (it.depth() > 16) {  // guards against symlink loops
					it.disable_recursion_pending();
				}
				add(*it);
			}
		} else {
			for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
				add(*it);
			}
		}
		auto key = [&](const fs::path& p) {
			auto k = p.lexically_relative(folder).wstring();
			std::ranges::transform(k, k.begin(), ::towlower);
			return k;
		};
		std::ranges::sort(images, [&](const fs::path& a, const fs::path& b) { return key(a) < key(b); });
		return images;
	}

	std::string Utf8(const fs::path& p)
	{
		auto s = p.u8string();
		return std::string(s.begin(), s.end());
	}

	std::string Name(const fs::path& p)
	{
		auto relative = p.lexically_relative(settings.FolderPath());
		return Utf8(relative.empty() || relative.begin()->wstring() == L".." ? p.filename() : relative);
	}

	class Slideshow
	{
	public:
		static Slideshow& Get()
		{
			static Slideshow instance;
			return instance;
		}

		// Main thread: the main menu opened.
		void Start()
		{
			if (_running) {
				return;
			}
			settings.Load();
			auto images = FindImages(settings.FolderPath(), settings.subfolders);
			if (images.empty()) {
				const auto help = fs::path(win32::GameDirectory()) / LR"(Data\SKSE\Plugins\MainMenuBackgrounds\NoPictures.png)";
				logger::info("No images in {}; showing the instructions picture", Utf8(settings.FolderPath()));
				std::error_code ec;
				if (!fs::is_regular_file(help, ec)) {
					logger::warn("{} is missing too", Utf8(help));
					return;
				}
				images.push_back(help);
			}

			const auto screen = RE::BSGraphics::Renderer::GetScreenSize();
			const std::uint32_t screenWidth = screen.width ? screen.width : 1920;
			const std::uint32_t screenHeight = screen.height ? screen.height : 1080;
			Layout layout;
			layout.height = std::min(screenHeight, settings.maxHeight);
			layout.width = static_cast<std::uint32_t>(std::lround(layout.height * kPanelAspect));
			const double screenAspect = static_cast<double>(screenWidth) / screenHeight;
			layout.region = std::min(layout.width, static_cast<std::uint32_t>(std::lround(layout.height * screenAspect)));

			logger::info("Main menu opened: {} image(s), {}x{} screen, {:.1f}s per image, {}", images.size(),
				screenWidth, screenHeight, settings.secondsPerImage, settings.shuffle ? "shuffled" : "in name order");
			logger::info("Subfolders are {}", settings.subfolders ? "included" : "ignored");

			_running = true;
			_skip = false;
			const auto generation = ++_generation;
			_worker = std::jthread([this, generation, layout, images = std::move(images)](std::stop_token stop) mutable {
				Run(stop, generation, layout, std::move(images));
			});
		}

		// Main thread: the skip key was pressed.
		void Skip()
		{
			if (_running) {
				_skip = true;
				_wake.notify_all();
			}
		}

		// Main thread: the main menu closed.
		void Stop()
		{
			if (!_running) {
				return;
			}
			_running = false;
			++_generation;  // pictures still on their way are dropped
			_worker.request_stop();
			_wake.notify_all();
			_worker = {};  // joins the worker
			Restore();
			logger::info("Main menu closed: slideshow stopped");
		}

	private:
		struct Layout
		{
			std::uint32_t width{ 0 };   // canvas (whole panel)
			std::uint32_t height{ 0 };
			std::uint32_t region{ 0 };  // part of the canvas the screen shows
		};

		// Worker thread: decode, upload and hand pictures to the main thread.
		void Run(std::stop_token stop, std::uint64_t generation, Layout layout, std::vector<fs::path> images)
		{
			win32::ComScope com;
			std::mt19937    random{ std::random_device{}() };
			if (settings.shuffle) {
				std::ranges::shuffle(images, random);
			}

			auto*       device = RE::BSGraphics::Renderer::GetDevice();
			std::size_t shown = 0;
			for (std::size_t i = 0; !stop.stop_requested(); ++i) {
				if (i > 0 && i % images.size() == 0) {
					if (shown == 0) {
						logger::warn("None of the images could be loaded; keeping the placeholder");
						return;
					}
					if (images.size() == 1) {
						return;  // one picture: nothing to cycle
					}
					if (settings.shuffle) {
						const auto last = images.back();
						std::ranges::shuffle(images, random);
						if (images.front() == last) {  // avoid showing the same picture twice in a row
							std::swap(images.front(), images.back());
						}
					}
				}

				const auto& path = images[i % images.size()];
				const auto  started = std::chrono::steady_clock::now();
				win32::Canvas canvas;
				std::string   error;
				void*         view = nullptr;
				if (win32::LoadOntoCanvas(path.wstring(), layout.width, layout.height, layout.region, settings.fit, canvas, error)) {
					view = win32::CreateShaderResourceView(device, canvas, error);
				}
				if (!view) {
					logger::warn("Skipping {}: {}", Name(path), error);
					continue;
				}
				logger::info("Showing {}", Name(path));
				++shown;
				SKSE::GetTaskInterface()->AddTask([this, view, generation]() { Apply(view, generation); });

				if (images.size() == 1) {
					return;
				}
				const auto wait = std::chrono::duration<double>(settings.secondsPerImage) - (std::chrono::steady_clock::now() - started);
				std::unique_lock lock(_waitMutex);
				if (_wake.wait_for(lock, stop, std::chrono::duration_cast<std::chrono::milliseconds>(wait), [this] { return _skip.load(); })) {
					logger::info("Skipped");
				}
				_skip = false;
			}
		}

		RE::NiSourceTexture* Texture()
		{
			if (!_texture) {
				RE::NiPointer<RE::NiTexture> texture;
				RE::BSShaderManager::GetTexture(kTexturePath, true, texture, false);
				_texture = texture;
			}
			return _texture ? netimmerse_cast<RE::NiSourceTexture*>(_texture.get()) : nullptr;
		}

		// Main thread: show a new picture.
		void Apply(void* view, std::uint64_t generation)
		{
			if (generation != _generation) {
				win32::Release(view);
				return;
			}
			auto* source = Texture();
			if (!source || !source->rendererTexture) {
				logger::error("The background texture {} is not loaded; is the mod's logo.nif overridden by another mod?", kTexturePath);
				win32::Release(view);
				return;
			}
			auto& target = *source->rendererTexture;
			if (!_original) {
				_original = target.resourceView;
				logger::info("Background texture found ({}); swapping in pictures", static_cast<const void*>(source));
			}
			target.resourceView = static_cast<REX::W32::ID3D11ShaderResourceView*>(view);
			win32::Release(_current);
			_current = view;
		}

		// Main thread: put the original texture back.
		void Restore()
		{
			if (auto* source = Texture(); source && source->rendererTexture && _original) {
				source->rendererTexture->resourceView = _original;
			}
			_original = nullptr;
			win32::Release(_current);
			_current = nullptr;
			_texture.reset();
		}

		bool                                         _running{ false };
		std::atomic<std::uint64_t>                   _generation{ 0 };
		std::jthread                                 _worker;
		std::mutex                                   _waitMutex;
		std::condition_variable_any                  _wake;
		std::atomic<bool>                            _skip{ false };
		RE::NiPointer<RE::NiTexture>                 _texture;
		REX::W32::ID3D11ShaderResourceView*          _original{ nullptr };
		void*                                        _current{ nullptr };
	};

	class MenuWatcher : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
	{
	public:
		static MenuWatcher* Get()
		{
			static MenuWatcher instance;
			return &instance;
		}

		RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
		{
			if (event && std::string_view(event->menuName.c_str()) == RE::MainMenu::MENU_NAME) {
				if (event->opening) {
					Slideshow::Get().Start();
				} else {
					Slideshow::Get().Stop();
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	class KeyWatcher : public RE::BSTEventSink<RE::InputEvent*>
	{
	public:
		static KeyWatcher* Get()
		{
			static KeyWatcher instance;
			return &instance;
		}

		RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* events, RE::BSTEventSource<RE::InputEvent*>*) override
		{
			if (!events || settings.skipKey == kNoKey) {
				return RE::BSEventNotifyControl::kContinue;
			}
			for (auto* event = *events; event; event = event->next) {
				if (event->GetEventType() != RE::INPUT_EVENT_TYPE::kButton || event->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
					continue;
				}
				const auto* button = event->AsButtonEvent();
				if (button && button->IsDown() && button->GetIDCode() == settings.skipKey && SkipAllowed()) {
					Slideshow::Get().Skip();
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}

	private:
		static bool SkipAllowed()
		{
			auto* ui = RE::UI::GetSingleton();
			// Not while typing in the console.
			return ui && ui->IsMenuOpen(RE::MainMenu::MENU_NAME) && !ui->IsMenuOpen(RE::Console::MENU_NAME);
		}
	};

	bool registered = false;

	void RegisterAndCatchUp()
	{
		auto* ui = RE::UI::GetSingleton();
		if (!ui) {
			return;
		}
		if (!registered) {
			ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuWatcher::Get());
			if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
				input->AddEventSink(KeyWatcher::Get());
			}
			registered = true;
			logger::info("Watching for the main menu");
		}
		if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME)) {
			Slideshow::Get().Start();  // the menu opened before we were listening
		}
	}

	void OnMessage(SKSE::MessagingInterface::Message* message)
	{
		switch (message->type) {
		case SKSE::MessagingInterface::kInputLoaded:
		case SKSE::MessagingInterface::kDataLoaded:
			RegisterAndCatchUp();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
	SKSE::Init(skse);
	logger::info("{} {} loaded", SKSE::GetPluginName(), SKSE::GetPluginVersion().string("."));
	settings.Load();
	logger::info("Image folder: {}", Utf8(settings.FolderPath()));
	return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
