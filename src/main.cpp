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

	struct Settings
	{
		double        secondsPerImage{ 8.0 };
		bool          shuffle{ true };
		bool          subfolders{ true };
		win32::Fit    fit{ win32::Fit::Fit };
		std::wstring  folder{ L"MainMenuBackgrounds" };
		std::uint32_t maxHeight{ 2160 };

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
			const auto generation = ++_generation;
			_worker = std::jthread([this, generation, layout, images = std::move(images)](std::stop_token stop) mutable {
				Run(stop, generation, layout, std::move(images));
			});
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
				_wake.wait_for(lock, stop, std::chrono::duration_cast<std::chrono::milliseconds>(wait), [] { return false; });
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

	bool registered = false;

	void RegisterAndCatchUp()
	{
		auto* ui = RE::UI::GetSingleton();
		if (!ui) {
			return;
		}
		if (!registered) {
			ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuWatcher::Get());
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
