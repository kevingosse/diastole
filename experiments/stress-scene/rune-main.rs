//! 300 cards, each with an animated box-shadow and an animated bar: the same scene as stress.html.
use rune::{AppSpec, Color, Cx, Cycle, Easing, El, LoopSpec, Shadow, ShadowBeat, ShadowSequence, TextStyle, el, text};
use std::sync::OnceLock;
static MODE: OnceLock<u8> = OnceLock::new();
/// 0 plain, 1 expert (opacity cycle + slide in a square clip), 2 opacity cycles only
fn mode() -> u8 { *MODE.get_or_init(|| std::env::var("STRESS_MODE").ok().and_then(|v| v.parse().ok()).unwrap_or(0)) }
static PULSE: [(f32, f32); 5] = [(0.0, 0.27), (0.25, 0.63), (0.5, 1.0), (0.75, 0.63), (1.0, 0.27)];
static DIM: [(f32, f32); 3] = [(0.0, 0.1), (0.5, 1.0), (1.0, 0.1)];

static GLOW: [ShadowBeat; 3] = [
    ShadowBeat::new(0.0).offset(0.0, 1.0).blur(4.0).alpha(0.27),
    ShadowBeat::new(1.6).offset(0.0, 4.0).blur(18.0).alpha(1.0),
    ShadowBeat::new(3.2).offset(0.0, 1.0).blur(4.0).alpha(0.27),
];
fn hex(v: u32, a: f32) -> Color { Color::srgb(v).alpha(a) }

fn expert(i: u32, x: f32, y: f32, cw: f32) -> [El; 2] {
    let glow = el().key(format!("g{i}")).absolute(x, y).size(cw, 44.0).radius(8.0).a11y_hidden()
        .box_shadow(Shadow { x: 0.0, y: 4.0, blur: 18.0, spread: 0.0, color: hex(0x5b8cff, 0.69), inset: false })
        .looping(LoopSpec::cycle(Cycle { period: 3.2, phase: (i as f32 * 0.037 / 3.2).fract(), stops: &PULSE, still: 0.3, fps: Cycle::DISPLAY_RATE }));
    let bar = el().key(format!("b{i}")).absolute(0.0, 0.0).size(cw - 16.0, 6.0).radius(3.0).a11y_hidden()
        .linear_gradient(90.0, [(0.0, hex(0x5b8cff, 1.0)), (1.0, hex(0xb05bff, 1.0))]);
    let bar = if mode() == 2 { bar.looping(LoopSpec::cycle(Cycle { period: 4.2, phase: (i as f32 * 0.053 / 4.2).fract(), stops: &DIM, still: 1.0, fps: Cycle::DISPLAY_RATE })) }
        else { bar.looping(LoopSpec { delay: i as f64 * 0.053 % 4.2, ..LoopSpec::slide(2.1, [-0.9, 0.0], [-0.1, 0.0]) }) };
    let track = el().absolute(7.0, 28.0).size(cw - 16.0, 6.0).fill(hex(0x10121a, 1.0)).clip_x().child(bar);
    let label = text(format!("cpu {:.1}%", (i as f32 * 7.3) % 100.0)).font(TextStyle::new(10.0, 400.0)).color(hex(0xdfe3ec, 1.0)).absolute(7.0, 6.0);
    let card = el().key(format!("c{i}")).absolute(x, y).size(cw, 44.0).radius(8.0).border(1.0, hex(0x353a47, 1.0))
        .gradient(hex(0x242833, 1.0), hex(0x1a1d25, 1.0)).child(label).child(track);
    [glow, card]
}

struct State;
fn view(_: &State, _: &mut Cx<State>) -> El {
    let cw = (1200.0 - 24.0 - 19.0 * 8.0) / 20.0;
    if mode() > 0 {
        let cards = (0..300u32).flat_map(move |i| expert(i, 12.0 + (i % 20) as f32 * (cw + 8.0), 12.0 + (i / 20) as f32 * 52.0, cw));
        return el().key("root").w_full().h_full().gradient(hex(0x14161c, 1.0), hex(0x0c0d11, 1.0)).children(cards);
    }
    let cards = (0..300u32).map(move |i| {
        let (x, y) = (12.0 + (i % 20) as f32 * (cw + 8.0), 12.0 + (i / 20) as f32 * 52.0);
        let glow = i as f64 * 0.037 % 3.2;
        let slide = i as f64 * 0.053 % 4.2;
        let bar = el().absolute(0.0, 0.0).size(cw - 16.0, 6.0).radius(3.0)
            .linear_gradient(90.0, [(0.0, hex(0x5b8cff, 1.0)), (1.0, hex(0xb05bff, 1.0))])
            .looping(LoopSpec { delay: slide, ..LoopSpec::slide(2.1, [-0.9, 0.0], [-0.1, 0.0]).easing(Easing::EASE_IN_OUT) });
        let track = el().absolute(7.0, 28.0).size(cw - 16.0, 6.0).radius(3.0).fill(hex(0x10121a, 1.0)).clip_rounded(3.0).child(bar);
        let label = text(format!("cpu {:.1}%", (i as f32 * 7.3) % 100.0)).font(TextStyle::new(10.0, 400.0)).color(hex(0xdfe3ec, 1.0)).absolute(7.0, 6.0);
        el().key(format!("c{i}")).absolute(x, y).size(cw, 44.0).radius(8.0).border(1.0, hex(0x353a47, 1.0))
            .gradient(hex(0x242833, 1.0), hex(0x1a1d25, 1.0))
            .box_shadow(Shadow { x: 0.0, y: 4.0, blur: 18.0, spread: 0.0, color: hex(0x5b8cff, 0.69), inset: false })
            .shadow_sequence(ShadowSequence::new(&GLOW).repeating().delay(glow))
            .child(label).child(track)
    });
    el().key("root").w_full().h_full().gradient(hex(0x14161c, 1.0), hex(0x0c0d11, 1.0)).children(cards)
}
fn main() { rune::run(AppSpec::<State> { ..AppSpec::new("Rune stress", (1200.0, 800.0), || State, view) }); }
