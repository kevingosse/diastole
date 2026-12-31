#include "outline.h"
#include "com.h"

namespace dia {
namespace {

class OutlineSink : public StackObject<IDWriteGeometrySink> {
public:
    explicit OutlineSink(Outline& outline) : outline_(outline) {}

    void STDMETHODCALLTYPE SetFillMode(D2D1_FILL_MODE) override {}
    void STDMETHODCALLTYPE SetSegmentFlags(D2D1_PATH_SEGMENT) override {}
    void STDMETHODCALLTYPE BeginFigure(D2D1_POINT_2F start, D2D1_FIGURE_BEGIN) override { add(Outline::MOVE, { start }); }
    void STDMETHODCALLTYPE AddLines(const D2D1_POINT_2F* points, UINT32 count) override {
        for (UINT32 i = 0; i < count; i++)
            add(Outline::LINE, { points[i] });
    }
    void STDMETHODCALLTYPE AddBeziers(const D2D1_BEZIER_SEGMENT* curves, UINT32 count) override {
        for (UINT32 i = 0; i < count; i++)
            add(Outline::CUBIC, { curves[i].point1, curves[i].point2, curves[i].point3 });
    }
    void STDMETHODCALLTYPE EndFigure(D2D1_FIGURE_END) override { add(Outline::CLOSE, {}); }
    HRESULT STDMETHODCALLTYPE Close() override { return S_OK; }

private:
    void add(Outline::Verb verb, std::initializer_list<D2D1_POINT_2F> points) {
        outline_.verbs.push_back(verb);
        for (const D2D1_POINT_2F& p : points)
            outline_.points.insert(outline_.points.end(), { p.x, p.y });
    }
    Outline& outline_;
};

}  // namespace

Outline glyph_outline(IDWriteFontFace* face, uint16_t glyph, float size) {
    Outline outline;
    OutlineSink sink(outline);
    if (FAILED(face->GetGlyphRunOutline(size, &glyph, nullptr, nullptr, 1, FALSE, FALSE, &sink)))
        return {};
    return outline;
}

}  // namespace dia
