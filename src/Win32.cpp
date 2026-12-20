// Windows-only code. This file deliberately does not use the CommonLib
// precompiled header (see CMakeLists.txt).

#ifndef WIN32_LEAN_AND_MEAN
#	define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#	define NOMINMAX
#endif
#include <windows.h>

#include <d3d11.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Win32.h"

using Microsoft::WRL::ComPtr;

namespace win32
{
	namespace
	{
		std::string Describe(const char* what, HRESULT hr)
		{
			char buffer[96];
			std::snprintf(buffer, sizeof(buffer), "%s failed (0x%08lX)", what, static_cast<unsigned long>(hr));
			return buffer;
		}

		// EXIF orientation (1-8) of a decoded frame, or 1 when there is none.
		int Orientation(IWICBitmapFrameDecode* frame)
		{
			ComPtr<IWICMetadataQueryReader> query;
			if (FAILED(frame->GetMetadataQueryReader(&query))) {
				return 1;
			}
			for (const wchar_t* name : { L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}" }) {
				PROPVARIANT value;
				PropVariantInit(&value);
				int result = 0;
				if (SUCCEEDED(query->GetMetadataByName(name, &value)) && value.vt == VT_UI2) {
					result = value.uiVal;
				}
				PropVariantClear(&value);
				if (result >= 1 && result <= 8) {
					return result;
				}
			}
			return 1;
		}

		WICBitmapTransformOptions TransformFor(int orientation)
		{
			switch (orientation) {
			case 2:
				return WICBitmapTransformFlipHorizontal;
			case 3:
				return WICBitmapTransformRotate180;
			case 4:
				return WICBitmapTransformFlipVertical;
			case 5:  // transpose
				return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
			case 6:
				return WICBitmapTransformRotate90;
			case 7:  // transverse
				return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
			case 8:
				return WICBitmapTransformRotate270;
			default:
				return WICBitmapTransformRotate0;
			}
		}
	}

	ComScope::ComScope()
	{
		const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		_initialised = SUCCEEDED(hr);  // S_FALSE (already initialised) also needs a matching uninitialise
	}

	ComScope::~ComScope()
	{
		if (_initialised) {
			CoUninitialize();
		}
	}

	bool LoadOntoCanvas(const std::wstring& path, std::uint32_t canvasWidth, std::uint32_t canvasHeight,
		std::uint32_t regionWidth, Fit fit, Canvas& out, std::string& error)
	{
		regionWidth = std::clamp<std::uint32_t>(regionWidth, 1, canvasWidth);

		ComPtr<IWICImagingFactory> factory;
		HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
		if (FAILED(hr)) {
			error = Describe("Creating the image decoder", hr);
			return false;
		}

		ComPtr<IWICBitmapDecoder> decoder;
		hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
		if (FAILED(hr)) {
			error = Describe("Opening the image (unsupported format?)", hr);
			return false;
		}
		ComPtr<IWICBitmapFrameDecode> frame;
		hr = decoder->GetFrame(0, &frame);
		if (FAILED(hr)) {
			error = Describe("Reading the image", hr);
			return false;
		}

		ComPtr<IWICBitmapSource> source = frame;
		if (const int orientation = Orientation(frame.Get()); orientation != 1) {
			ComPtr<IWICBitmapFlipRotator> rotator;
			if (SUCCEEDED(factory->CreateBitmapFlipRotator(&rotator)) &&
				SUCCEEDED(rotator->Initialize(frame.Get(), TransformFor(orientation)))) {
				source = rotator;
			}
		}

		// Premultiplied RGBA: transparent areas come out black, which is what we want.
		ComPtr<IWICFormatConverter> converter;
		hr = factory->CreateFormatConverter(&converter);
		if (SUCCEEDED(hr)) {
			hr = converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
		}
		if (FAILED(hr)) {
			error = Describe("Converting the image", hr);
			return false;
		}

		UINT sourceWidth = 0, sourceHeight = 0;
		converter->GetSize(&sourceWidth, &sourceHeight);
		if (sourceWidth == 0 || sourceHeight == 0) {
			error = "The image is empty";
			return false;
		}

		// Size of the picture after scaling, and the part of it that is copied.
		const double scaleX = static_cast<double>(regionWidth) / sourceWidth;
		const double scaleY = static_cast<double>(canvasHeight) / sourceHeight;
		double       scaleW = scaleX, scaleH = scaleY;  // stretch
		if (fit == Fit::Fit) {
			scaleW = scaleH = std::min(scaleX, scaleY);
		} else if (fit == Fit::Fill) {
			scaleW = scaleH = std::max(scaleX, scaleY);
		}
		const UINT scaledWidth = std::max<UINT>(1, static_cast<UINT>(std::lround(sourceWidth * scaleW)));
		const UINT scaledHeight = std::max<UINT>(1, static_cast<UINT>(std::lround(sourceHeight * scaleH)));

		ComPtr<IWICBitmapScaler> scaler;
		hr = factory->CreateBitmapScaler(&scaler);
		if (SUCCEEDED(hr)) {
			hr = scaler->Initialize(converter.Get(), scaledWidth, scaledHeight, WICBitmapInterpolationModeHighQualityCubic);
			if (FAILED(hr)) {  // Windows 8.1 and older lack the high-quality cubic filter
				hr = scaler->Initialize(converter.Get(), scaledWidth, scaledHeight, WICBitmapInterpolationModeFant);
			}
		}
		if (FAILED(hr)) {
			error = Describe("Resizing the image", hr);
			return false;
		}

		const UINT copyWidth = std::min<UINT>(scaledWidth, regionWidth);
		const UINT copyHeight = std::min<UINT>(scaledHeight, canvasHeight);
		const WICRect sourceRect{
			static_cast<INT>((scaledWidth - copyWidth) / 2), static_cast<INT>((scaledHeight - copyHeight) / 2),
			static_cast<INT>(copyWidth), static_cast<INT>(copyHeight)
		};
		const UINT destX = (canvasWidth - regionWidth) / 2 + (regionWidth - copyWidth) / 2;
		const UINT destY = (canvasHeight - copyHeight) / 2;

		out.width = canvasWidth;
		out.height = canvasHeight;
		out.rgba.assign(static_cast<std::size_t>(canvasWidth) * canvasHeight * 4, 0);
		const UINT stride = canvasWidth * 4;
		BYTE*      dest = out.rgba.data() + static_cast<std::size_t>(destY) * stride + static_cast<std::size_t>(destX) * 4;
		const UINT bufferSize = (copyHeight - 1) * stride + copyWidth * 4;
		hr = scaler->CopyPixels(&sourceRect, stride, bufferSize, dest);
		if (FAILED(hr)) {
			error = Describe("Copying the image", hr);
			return false;
		}
		for (std::size_t i = 3; i < out.rgba.size(); i += 4) {
			out.rgba[i] = 255;  // fully opaque
		}
		return true;
	}

	void* CreateShaderResourceView(void* d3d11Device, const Canvas& canvas, std::string& error)
	{
		auto* device = static_cast<ID3D11Device*>(d3d11Device);
		if (!device || canvas.rgba.empty()) {
			error = "No graphics device or no picture";
			return nullptr;
		}

		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = canvas.width;
		desc.Height = canvas.height;
		desc.MipLevels = 1;
		desc.ArraySize = 1;
		desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		desc.SampleDesc.Count = 1;
		desc.Usage = D3D11_USAGE_IMMUTABLE;
		desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

		D3D11_SUBRESOURCE_DATA data{};
		data.pSysMem = canvas.rgba.data();
		data.SysMemPitch = canvas.width * 4;

		ComPtr<ID3D11Texture2D> texture;
		HRESULT hr = device->CreateTexture2D(&desc, &data, &texture);
		if (FAILED(hr)) {
			error = Describe("Creating the GPU texture", hr);
			return nullptr;
		}
		ComPtr<ID3D11ShaderResourceView> view;
		hr = device->CreateShaderResourceView(texture.Get(), nullptr, &view);
		if (FAILED(hr)) {
			error = Describe("Creating the texture view", hr);
			return nullptr;
		}
		return view.Detach();  // the view keeps the texture alive
	}

	void AddRef(void* comObject)
	{
		if (comObject) {
			static_cast<IUnknown*>(comObject)->AddRef();
		}
	}

	void Release(void* comObject)
	{
		if (comObject) {
			static_cast<IUnknown*>(comObject)->Release();
		}
	}

	std::wstring GameDirectory()
	{
		std::wstring path(MAX_PATH, L'\0');
		for (;;) {
			const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
			if (length == 0) {
				return L".";
			}
			if (length < path.size()) {
				path.resize(length);
				break;
			}
			path.resize(path.size() * 2);
		}
		const auto slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? L"." : path.substr(0, slash);
	}

	std::wstring IniString(const std::wstring& file, const wchar_t* section, const wchar_t* key, const wchar_t* fallback)
	{
		wchar_t buffer[1024];
		GetPrivateProfileStringW(section, key, fallback, buffer, static_cast<DWORD>(std::size(buffer)), file.c_str());
		std::wstring value(buffer);
		// allow "value ; comment"
		if (const auto comment = value.find_first_of(L";#"); comment != std::wstring::npos) {
			value.erase(comment);
		}
		while (!value.empty() && iswspace(value.back())) {
			value.pop_back();
		}
		return value;
	}
}
