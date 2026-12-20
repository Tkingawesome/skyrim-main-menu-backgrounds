#pragma once
// Windows-only helpers: image decoding (WIC), GPU textures (D3D11) and INI
// reading. Kept free of CommonLib headers so the two never clash; the
// interface uses only standard types and opaque pointers.

#include <cstdint>
#include <string>
#include <vector>

namespace win32
{
	enum class Fit
	{
		Fit,      // whole image visible, black bars
		Fill,     // covers the screen, edges cropped
		Stretch,  // distorted to the screen
	};

	// A picture ready for the GPU: RGBA, 8 bits per channel, opaque.
	struct Canvas
	{
		std::uint32_t              width{ 0 };
		std::uint32_t              height{ 0 };
		std::vector<std::uint8_t>  rgba;
	};

	// Initialises COM on the calling thread for as long as it lives.
	class ComScope
	{
	public:
		ComScope();
		~ComScope();
		ComScope(const ComScope&) = delete;
		ComScope& operator=(const ComScope&) = delete;

	private:
		bool _initialised{ false };
	};

	// Decodes an image file (any format Windows can read: PNG, JPEG, BMP, TIFF,
	// GIF, DDS and, with the codecs installed, WebP/HEIF), applies its EXIF
	// rotation and draws it onto a black canvas of canvasWidth x canvasHeight.
	// The picture is placed in a centred region regionWidth wide, which is the
	// part of the canvas the screen actually shows.
	bool LoadOntoCanvas(const std::wstring& path, std::uint32_t canvasWidth, std::uint32_t canvasHeight,
		std::uint32_t regionWidth, Fit fit, Canvas& out, std::string& error);

	// Creates an immutable texture and shader resource view on the given
	// ID3D11Device. Returns the ID3D11ShaderResourceView* (one reference held
	// by the caller) or nullptr.
	void* CreateShaderResourceView(void* d3d11Device, const Canvas& canvas, std::string& error);

	void AddRef(void* comObject);
	void Release(void* comObject);

	// Folder containing the game executable (SkyrimSE.exe), without a trailing slash.
	std::wstring GameDirectory();

	// Reads a value from an INI file; returns fallback if missing.
	std::wstring IniString(const std::wstring& file, const wchar_t* section, const wchar_t* key, const wchar_t* fallback);
}
