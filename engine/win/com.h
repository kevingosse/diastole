#pragma once
#include <d2d1.h>        // for the interface of outlines, which is Direct2D's
#include <dwrite_3.h>
#include <string_view>

namespace dia {

// The COM objects that DirectWrite calls back live on the stack of their caller, so counting references is pointless.
template <typename Interface> class StackObject : public Interface {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
        const bool known = id == __uuidof(Interface) || id == __uuidof(IUnknown);
        *out = known ? this : nullptr;
        return known ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
};

// Text for DirectWrite to look at.
class TextSource : public StackObject<IDWriteTextAnalysisSource> {
public:
    explicit TextSource(std::wstring_view text, const wchar_t* locale = L"") : text_(text), locale_(locale) {}

    HRESULT STDMETHODCALLTYPE GetTextAtPosition(UINT32 position, const WCHAR** text, UINT32* length) override {
        const bool inside = position < text_.size();
        *text = inside ? text_.data() + position : nullptr;
        *length = inside ? UINT32(text_.size()) - position : 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTextBeforePosition(UINT32 position, const WCHAR** text, UINT32* length) override {
        const bool inside = position > 0 && position <= text_.size();
        *text = inside ? text_.data() : nullptr;
        *length = inside ? position : 0;
        return S_OK;
    }
    DWRITE_READING_DIRECTION STDMETHODCALLTYPE GetParagraphReadingDirection() override {
        return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    }
    HRESULT STDMETHODCALLTYPE GetLocaleName(UINT32 position, UINT32* length, const WCHAR** name) override {
        *length = UINT32(text_.size()) - position;
        *name = locale_;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetNumberSubstitution(UINT32 position, UINT32* length, IDWriteNumberSubstitution** result) override {
        *length = UINT32(text_.size()) - position;
        *result = nullptr;
        return S_OK;
    }

private:
    std::wstring_view text_;
    const wchar_t* locale_;
};

}  // namespace dia
