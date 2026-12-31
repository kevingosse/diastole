// Makes declarations of everything that the kit lets a UI write: each keyword of css-tree's grammar at least once,
// and a few typical values for each type. Only what passes the kit's own check is kept.
// Usage: node kit_values.mjs [KIT FOLDER] > values.txt       one declaration per line
import { createRequire } from 'node:module'
import { fileURLToPath, pathToFileURL } from 'node:url'
import { resolve, dirname } from 'node:path'

const here = dirname(fileURLToPath(import.meta.url))

export async function kitValues(kit = resolve(here, '../../../../kit')) {
  const require = createRequire(resolve(kit, 'package.json'))
  const load = (path) => import(pathToFileURL(path).href)
  const { lexer } = await load(require.resolve('css-tree'))
  const { PROPERTIES } = await load(resolve(kit, 'src/check/rules.mjs'))
  const { checkCss } = await load(resolve(kit, 'src/check/css.mjs'))
  const passes = (property, value) => checkCss(`a { ${property}: ${value} }`, 0).problems.every(({ code }) => code.startsWith('W_'))

  const COLORS = ['red', 'transparent', 'currentcolor', '#f80', '#ff8800cc', 'rgb(1 2 3 / 50%)', 'hsl(120deg 50% 40%)', 'oklch(0.7 0.1 200)', 'color-mix(in oklch, red 30%, blue)', 'light-dark(#fff, #000)', 'canvastext']
  const LENGTHS = ['0', '10px', '1.5em', '2rem', 'calc(1em + 2px)']
  const BOTH = [...LENGTHS, '50%', 'calc(50% - 4px)', 'clamp(4px, 10%, 2em)', 'min(10px, 5%)']
  const IMAGES = ['linear-gradient(red, blue)', 'url(a.png)', 'radial-gradient(circle at 20% 30%, red, blue 40px)', 'conic-gradient(from 90deg, red, blue)', 'repeating-linear-gradient(45deg, red 0 10px, blue 0 20px)']

  /** Typical values. What isn't here is taken apart until it is. */
  const TYPICAL = {
    length: LENGTHS, 'length-percentage': BOTH, percentage: ['50%', '0%'], number: ['1.5', '0', '1'], integer: ['2', '1'], zero: ['0'],
    angle: ['45deg', '0.1turn', '1rad', '50grad'], 'angle-percentage': ['45deg', '25%'], time: ['200ms', '0.5s'], flex: ['1fr', '0.5fr'], resolution: ['2dppx', '2x', '96dpi'],
    ident: ['box'], 'custom-ident': ['box'], 'dashed-ident': ['--box'], 'custom-property-name': ['--box'], string: ['"a"'], url: ['url(a.png)', 'url("a.png")'], 'hex-color': ['#f80'],
    'declaration-value': ['1px'], 'any-value': ['1px'], dimension: ['1px'], 'attr-unit': ['px'], frequency: ['1khz'],
    'calc-sum': ['10px + 5px'], 'calc()': ['calc(10px + 5px)'], 'min()': ['min(10px, 2em)'], 'max()': ['max(10px, 2em)'], 'clamp()': ['clamp(1px, 2em, 30px)'], 'var()': [], 'attr()': ['attr(title)'],
    color: COLORS, image: IMAGES, gradient: IMAGES, position: ['center', 'left', '20% 30%', 'right 10px bottom 20px', 'top left', 'center 10px'],
    'family-name': ['"Segoe UI"', 'Arial'], 'counter-style': ['lower-roman', 'upper-alpha', 'decimal-leading-zero', 'square'], 'feature-tag-value': ['"tnum"', '"ss01" on', '"liga" 0', '"cv01" 2'],
    'alpha-value': ['0.5', '50%'], 'opacity-value': ['0.5', '50%'], 'line-names': ['[a]', '[a b]'], x: ['3'], y: ['4'], 'basic-shape': undefined,
  }
  // Where these are the point, they are written out completely.
  const COMPLETE = { color: ['color'], image: ['background-image'], gradient: ['background-image'] }

  let property = ''
  const TOO_MANY = 400

  /** All alternatives of a piece of grammar, the plainest first. `inside`: types being taken apart. */
  function expand(node, inside) {
    switch (node.type) {
      case 'Keyword': return [node.name]
      case 'Token': case 'String': return [node.value]
      case 'Comma': return [',']
      case 'Function': return [node.name + '(']
      case 'AtKeyword': return ['@' + node.name]
      case 'Type': return type(node.name, inside)
      case 'Property': return lexer.properties[node.name]?.syntax ? expand(lexer.properties[node.name].syntax, inside) : []
      case 'Multiplier': return multiplied(node, inside)
      case 'Group': return group(node, inside)
    }
    return []
  }

  function type(name, inside) {
    if (TYPICAL[name] && !COMPLETE[name]?.includes(property)) return TYPICAL[name]
    if (inside.includes(name)) return TYPICAL[name] ?? []
    const known = lexer.types[name]
    if (!known?.syntax) return TYPICAL[name] ?? []
    const all = expand(known.syntax, [...inside, name])
    return TYPICAL[name] ? [...new Set([...TYPICAL[name], ...all])] : all
  }

  function multiplied({ term, min, max, comma }, inside) {
    const one = expand(term, inside)
    if (one.length === 0) return min === 0 ? [''] : []
    const by = (count, from = 0) => Array.from({ length: count }, (_, i) => one[(from + i) % one.length]).join(comma ? ', ' : ' ')
    const out = min === 0 ? [''] : []
    const least = Math.max(min, 1)
    for (let i = 0; i < one.length; i++) out.push(least === 1 ? one[i] : by(least, i))
    for (let count = least + 1; count <= Math.min(max === 0 ? least + 2 : max, 4); count++) out.push(by(count, 1))
    return out
  }

  /** One thing at a time is changed, everything else stays at its plainest. */
  function each(parts) {
    if (parts.some((p) => p.length === 0)) return []
    const plain = parts.map((p) => p[0])
    const out = [plain]
    parts.forEach((p, i) => p.slice(1).forEach((x) => out.push(plain.map((y, k) => (k === i ? x : y)))))
    return out.map((words) => words.filter(Boolean).join(' '))
  }

  function group({ terms, combinator }, inside) {
    const parts = terms.map((t) => expand(t, inside))
    if (combinator === '|') return unique(parts.flat())
    if (combinator === '||') {
      const some = parts.filter((p) => p.length)
      const out = some.flat()
      if (some.length > 1) { out.push(some.map((p) => p[0]).join(' '), some.map((p) => p[p.length - 1]).join(' '), some.map((p) => p[0]).reverse().join(' ')) }
      for (let i = 0; i + 1 < some.length; i++) out.push(some[i][0] + ' ' + some[i + 1][0])
      return unique(out)
    }
    if (combinator === '&&') return unique([...each(parts), ...each([...parts].reverse())])
    return unique(each(parts))
  }

  const unique = (list) => [...new Set(list)].slice(0, TOO_MANY)

  const out = new Map()
  const add = (name, value) => {
    const tidy = value.replace(/\s+/g, ' ').replace(/\( /g, '(').replace(/ \)/g, ')').replace(/ ,/g, ',').trim()
    if (!tidy || !passes(name, tidy)) return
    if (!out.has(name)) out.set(name, new Set())
    out.get(name).add(tidy)
  }
  for (const name of PROPERTIES) {
    property = name.replace(/^-webkit-(?=user-select|mask|mask-image|backdrop-filter|background-clip|appearance|mask-composite)/, '')
    const known = lexer.properties[name] ?? lexer.properties[property]
    if (known?.syntax) for (const value of expand(known.syntax, [])) add(name, value)
    for (const value of WRITTEN[name] ?? WRITTEN[property] ?? []) add(name, value)
    for (const value of ['inherit', 'initial', 'unset', 'revert', 'revert-layer', 'var(--known)', 'var(--unknown, inherit)']) add(name, value)
  }
  for (const [name, values] of NEWER) for (const value of values) add(name, value)
  return [...out].flatMap(([name, values]) => [...values].map((value) => [name, value]))
}

/** Properties that css-tree doesn't know, or not everything of. */
const WRITTEN = {
  'app-region': ['drag', 'no-drag', 'none'], '-webkit-box-orient': ['vertical', 'horizontal'],
  'text-wrap': ['wrap', 'nowrap', 'balance', 'pretty', 'stable', 'wrap balance', 'nowrap pretty'], 'text-wrap-mode': ['wrap', 'nowrap'], 'text-wrap-style': ['auto', 'balance', 'stable', 'pretty', 'avoid-orphans'],
  'line-clamp': ['none', '3', '3 "..."', 'auto'], container: ['a / inline-size', 'a / size', 'a', 'none', 'a b / inline-size', 'a / inline-size scroll-state', 'a / normal', 'a / scroll-state'],
  'container-type': ['normal', 'size', 'inline-size', 'scroll-state', 'size scroll-state', 'inline-size scroll-state'], 'container-name': ['none', 'a', 'a b'],
  'scrollbar-gutter': ['auto', 'stable', 'stable both-edges'], 'animation-composition': ['replace', 'add', 'accumulate', 'add, replace'], 'transition-behavior': ['normal', 'allow-discrete', 'normal, allow-discrete'],
  'field-sizing': ['fixed', 'content'], 'mask-composite': ['add', 'subtract', 'intersect', 'exclude', 'add, exclude'], '-webkit-mask-composite': ['add', 'subtract', 'intersect', 'exclude', 'xor', 'source-over', 'source-in', 'source-out', 'destination-out'],
  mask: ['none', 'linear-gradient(red, transparent)', 'url(a.svg)', 'url(#a)', 'linear-gradient(red, transparent) center / 50% no-repeat', 'linear-gradient(red 0 0) content-box, linear-gradient(red 0 0)', 'linear-gradient(red 0 0) content-box exclude, linear-gradient(red 0 0)', 'linear-gradient(red 0 0) padding-box border-box', 'linear-gradient(red 0 0) luminance', 'url(a.png) left top repeat-x alpha'],
  'mask-image': ['none', 'url(#a)', 'linear-gradient(red, transparent), radial-gradient(red, transparent)'], 'mask-mode': ['alpha', 'luminance', 'match-source'],
  'vector-effect': ['none', 'non-scaling-stroke', 'non-scaling-size', 'fixed-position'], 'text-anchor': ['start', 'middle', 'end'],
  fill: ['none', 'red', 'currentcolor', 'url(#a)', 'url(#a) red', 'url(#a) none', 'context-fill', 'context-stroke', 'oklch(0.7 0.1 200)'], stroke: ['none', 'red', 'currentcolor', 'url(#a)', 'url(#a) red', 'context-fill', 'context-stroke'],
  'stroke-width': ['2', '2px', '1.5em', '10%', '0', 'calc(1px + 1em)'], 'stroke-dasharray': ['none', '4', '4 2', '4, 2', '4px 2px 1px', '10% 5%', '0'], 'stroke-dashoffset': ['4', '4px', '10%', '-4', '-2em'],
  'paint-order': ['normal', 'fill', 'stroke', 'markers', 'stroke fill', 'fill stroke', 'stroke fill markers', 'markers stroke', 'markers fill'],
  'stop-color': ['red', 'currentcolor', 'rgb(1 2 3 / 50%)'], 'stop-opacity': ['0.5', '50%', '2'],
  '-webkit-text-fill-color': ['red', 'transparent', 'currentcolor'], '-webkit-text-stroke': ['1px red', 'thin', 'medium currentcolor', 'thick blue', 'red', '0', '0.1em red', 'red 1px'],
  '-webkit-text-stroke-width': ['1px', 'thin', 'medium', 'thick', '0.1em'], '-webkit-text-stroke-color': ['red', 'currentcolor'],
  'overscroll-behavior': ['auto', 'contain', 'none', 'contain none', 'auto contain', 'none auto'], 'scroll-behavior': ['auto', 'smooth'],
  'font-size': ['xx-small', 'x-small', 'small', 'medium', 'large', 'x-large', 'xx-large', 'xxx-large', 'smaller', 'larger', 'math', '14px', '1.2em', '120%', 'clamp(1rem, 2vw, 3rem)'],
  'font-weight': ['1', '350', '1000', '450.5', 'bold', 'bolder', 'lighter'], 'font-stretch': ['condensed', 'ultra-expanded', '75%', '110.5%'], 'font-style': ['italic', 'oblique', 'oblique 10deg', 'normal'],
  'font-family': ['system-ui', 'ui-monospace, monospace', 'ui-rounded, "Segoe UI Variable", sans-serif', 'serif', 'emoji', 'cursive', 'fantasy', 'math', 'inherit', 'Segoe UI, Arial'],
  font: ['16px serif', 'bold 1.2em/1.5 "Segoe UI", sans-serif', 'italic small-caps 600 condensed 14px/normal system-ui', 'caption', 'menu', 'status-bar', 'inherit', '600 clamp(1rem, 2vw, 3rem)/1.1 Arial', '100 12px/20px ui-monospace, monospace'],
  'font-variant-numeric': ['tabular-nums', 'tabular-nums slashed-zero', 'lining-nums proportional-nums', 'oldstyle-nums', 'diagonal-fractions', 'stacked-fractions', 'ordinal'],
  'font-variant': ['small-caps', 'tabular-nums', 'none', 'all-small-caps', 'no-common-ligatures tabular-nums', 'normal'],
  'grid-template-columns': ['1fr 2fr', 'repeat(3, 1fr)', 'repeat(auto-fill, minmax(100px, 1fr))', 'repeat(auto-fit, minmax(min(100%, 200px), 1fr))', '[a] 1fr [b] 2fr [c]', 'minmax(0, 1fr) auto', 'fit-content(200px) 1fr', 'max-content min-content', 'subgrid', 'subgrid [a] [b]', 'masonry', 'repeat(2, [a] 10px [b])', 'calc(50% - 10px) 1fr', '1fr 0', '0fr'],
  'grid-template-rows': ['1fr 2fr', '0fr', 'auto 1fr auto', 'repeat(2, minmax(0, auto))', 'subgrid', 'fit-content(10%)'], 'grid-template-areas': ['"a b" "c c"', '"a . b"', '"a a" "a a"', 'none', '"a b" "a"'],
  'grid-template': ['none', '10px / 1fr', '"a b" 10px "c c" auto / 1fr 2fr', '[x] "a" 10px [y] / auto', 'auto 1fr / auto 1fr auto'], grid: ['auto-flow / 1fr 1fr', 'auto-flow dense 40px / 1fr', '10px / auto-flow 20px', '"a" "b"', 'none', '1fr / 1fr'],
  'grid-area': ['a', '1 / 2 / 3 / 4', 'span 2 / 1', '1 / 1', 'a / b', 'auto'], 'grid-column': ['1 / -1', 'span 2', '1 / span 2', 'a-start / a-end', '2', 'span a', 'span 2 a', '-2'], 'grid-row': ['1 / 3', 'span 2 / -1'],
  'grid-auto-flow': ['row', 'column', 'dense', 'row dense', 'column dense', 'dense column'], 'grid-auto-rows': ['40px', '1fr 2fr', 'minmax(0, auto)', 'max-content', 'fit-content(40px)'],
  content: ['""', '"a"', 'none', 'normal', '"a" attr(title) "b"', 'counter(n)', 'counter(n, upper-roman)', 'counters(n, ".")', 'attr(data-x)', 'url(a.png)', 'open-quote', 'close-quote', 'no-open-quote', '"\\201C"', '"a" / "b"', 'linear-gradient(red, blue)', '"\\A"'],
  'will-change': ['transform', 'opacity, transform', 'auto', 'scroll-position', 'contents', 'filter'], cursor: ['pointer', 'grab', 'url(a.cur), auto', 'url(a.cur) 2 3, pointer', 'image-set(url(a.png) 1x) 2 3, pointer'],
  'box-shadow': ['none', '0 1px red', 'inset 0 0 0 1px', '0 1px 2px 3px red', 'red 0 1px 2px', '0 1px red, inset 1px 0 blue', '0 0 calc(1em + 2px) currentcolor', 'inset red 1px 1px'], 'text-shadow': ['none', '0 1px red', '1px 1px 2px blue, 0 0 1em red', 'red 1px 1px'],
  filter: ['none', 'blur(4px)', 'blur()', 'brightness(50%) contrast(1.2)', 'drop-shadow(0 1px 2px red)', 'drop-shadow(red 0 1px)', 'hue-rotate(90deg)', 'hue-rotate(0.25turn)', 'url(#a)', 'url(#a) blur(2px)', 'saturate(calc(1 + 0.5))', 'opacity(0.5) invert(1) sepia(20%) grayscale()'],
  transform: ['none', 'translate(10px)', 'translate(-50%, -50%) rotate(45deg)', 'matrix(1, 0, 0, 1, 10, 20)', 'perspective(400px) rotateX(20deg)', 'perspective(none)', 'scale(1.2, 0.5)', 'scale(120%)', 'skew(10deg)', 'skew(10deg, 5deg)', 'skewX(1rad)', 'rotate(calc(90deg + 0.1turn))', 'translate3d(1px, 2px, 3px)', 'matrix3d(1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1)', 'rotate3d(1, 1, 0, 45deg)', 'scale3d(1, 2, 3)', 'rotate(0)', 'translateZ(1em)'],
  translate: ['none', '10px', '10px 50%', '10px 50% 3px', 'calc(50% - 1px)'], rotate: ['none', '45deg', 'x 45deg', '45deg y', '1 1 0 45deg', '0.25turn'], scale: ['none', '1.5', '1.5 2', '1 2 3', '150%', '50% 200%'],
  'transform-origin': ['center', 'top left', '10px 20%', 'bottom', 'right 5px', '10px 20px 30px', 'left 20px bottom 10px'], 'perspective-origin': ['center', '10px 20%', 'top'], perspective: ['none', '400px', '0', '10em'],
  'clip-path': ['none', 'circle(50%)', 'circle(50px at 10px 20%)', 'circle(closest-side)', 'circle(farthest-side at left)', 'circle()', 'ellipse(10px 20%)', 'ellipse()', 'inset(10px)', 'inset(1px 2% 3em 4px round 5px)', 'inset(0 round 1px 2px 3px 4px / 5px)', 'polygon(0 0, 100% 0, 50% 100%)', 'polygon(evenodd, 0 0, 1px 1px, 2px 0)', 'path("M0 0L10 0L10 10Z")', 'path(evenodd, "M0 0L10 0L10 10Z")', 'url(#a)', 'border-box', 'padding-box', 'circle(50%) content-box', 'rect(1px 10px 10px 1px)', 'rect(auto 10px auto 1px round 2px)', 'xywh(1px 2px 10px 20px)', 'xywh(0 0 100% 100% round 5px)', 'fill-box', 'view-box'],
  'aspect-ratio': ['auto', '1', '16 / 9', 'auto 1 / 2', '1.5 auto', '0 / 1'], 'object-position': ['center', '10px 20%', 'right 5px bottom 1em'], 'vertical-align': ['baseline', 'middle', 'top', 'bottom', 'text-top', 'text-bottom', 'sub', 'super', '4px', '-20%', '0.1em'],
  'background-position': ['center', 'left 10px top 20%', '10px, 20px 30px', 'right -5px center', 'bottom'], 'background-size': ['cover', 'contain', 'auto', '10px', '10px auto', '50% 20px, cover'], 'background-repeat': ['repeat-x', 'repeat-y', 'no-repeat', 'space', 'round', 'round space', 'no-repeat, repeat'],
  'background-clip': ['text', 'border-box', 'padding-box, text', 'content-box', 'border-area', 'border-area text'], 'background-blend-mode': ['multiply', 'screen, overlay', 'plus-lighter', 'normal'], 'background-image': ['none', 'url(a.png), linear-gradient(red, blue)', 'image-set(url(a.png) 1x, url(b.png) 2x)', 'cross-fade(url(a.png), red)', 'image-set("a.png" type("image/png"))'],
  background: ['none', 'red', 'url(a.png) center / cover no-repeat', 'linear-gradient(red, blue) 0 0 / 10px 10px, red', 'url(a.png) fixed', 'linear-gradient(red, blue) padding-box, blue border-box', 'left / 10px red', 'url(a.png) local', 'linear-gradient(red, blue) text'],
  'border-radius': ['10px', '10px 20%', '1px 2px 3px 4px', '10px / 20px', '1px 2px / 3px 4px 5px', '50%', '1e9px'], border: ['1px solid red', 'none', 'solid', '0', 'thin dashed', 'medium double currentcolor', 'red 2px dotted', '2px groove red', '3px ridge', '1px inset', '1px outset', 'hidden'],
  outline: ['none', '2px solid red', 'auto', 'auto 1px -webkit-focus-ring-color', 'solid', '0', '2px dashed'], 'outline-offset': ['2px', '-2px', '0.1em'], 'outline-style': ['auto', 'groove'], 'outline-color': ['red', 'auto', 'invert', 'currentcolor'],
  'text-decoration': ['none', 'underline', 'underline wavy red', 'line-through 2px', 'underline overline dotted', 'underline from-font', 'underline 10%', 'blink', 'spelling-error'], 'text-decoration-thickness': ['auto', 'from-font', '2px', '0.1em', '10%'], 'text-underline-offset': ['auto', '2px', '0.2em', '10%'],
  'white-space': ['normal', 'nowrap', 'pre', 'pre-wrap', 'pre-line', 'break-spaces', 'collapse', 'preserve nowrap', 'preserve-breaks', 'preserve-spaces', 'wrap', 'collapse balance'], 'tab-size': ['4', '20px', '2em', '0'], 'text-indent': ['10px', '10%', '-1em', '1em hanging', '1em each-line'],
  'text-align': ['start', 'end', 'left', 'right', 'center', 'justify', 'match-parent', '-webkit-center', 'justify-all'], 'text-transform': ['uppercase', 'lowercase', 'capitalize', 'none', 'full-width', 'full-size-kana', 'uppercase full-width', 'math-auto'], 'text-overflow': ['ellipsis', 'clip', '"-"', 'fade', 'ellipsis ellipsis'],
  'word-break': ['normal', 'break-all', 'keep-all', 'break-word', 'auto-phrase'], 'line-height': ['normal', '1.5', '20px', '1.5em', '150%', 'calc(1em + 4px)', '0'], 'letter-spacing': ['normal', '1px', '-0.02em', '5%', '0'], 'word-spacing': ['normal', '1px', '0.1em', '10%'],
  transition: ['none', 'all', 'all 0.2s', 'color 0.2s ease-out 1s, transform 1s linear(0, 0.5 20%, 1)', 'opacity 0.3s allow-discrete', '0.2s', 'transform 200ms cubic-bezier(0.2, 0, 0, 1.5) -50ms', '--x 1s', 'none 1s'], 'transition-property': ['none', 'all', 'color, transform', '--x', 'margin', 'unknown-thing', 'transform, all'],
  'transition-timing-function': ['ease', 'linear', 'ease-in', 'ease-out', 'ease-in-out', 'step-start', 'step-end', 'steps(3)', 'steps(3, jump-none)', 'steps(4, jump-both)', 'steps(2, jump-start)', 'steps(2, start)', 'steps(2, end)', 'cubic-bezier(0, 0, 1, 1)', 'linear(0, 1)', 'linear(0, 0.2 10% 20%, 1)', 'ease, linear'],
  animation: ['none', 'spin 1s', 'spin 1s linear infinite', 'spin 1s ease-in 2s 3 alternate both paused, fade 2s', '1s spin steps(4)', 'spin 1s infinite alternate-reverse backwards', 'none 1s', '"spin" 1s', 'spin auto'], 'animation-name': ['none', 'spin', 'spin, fade', '"spin"'], 'animation-iteration-count': ['infinite', '2', '1.5', '0', '1, infinite'], 'animation-duration': ['1s', '0s', '100ms, 2s', 'auto'],
  'color-scheme': ['light', 'dark', 'light dark', 'normal', 'only light', 'dark only', 'light mine'], 'accent-color': ['auto', 'red'], 'caret-color': ['auto', 'red'], 'scrollbar-color': ['auto', 'red blue', 'transparent transparent'], 'scrollbar-width': ['auto', 'thin', 'none'],
  'user-select': ['none', 'text', 'all', 'auto', 'contain'], 'touch-action': ['none', 'auto', 'manipulation', 'pan-x', 'pan-y pinch-zoom', 'pan-left pan-up'], 'pointer-events': ['none', 'auto', 'all', 'fill', 'stroke', 'visiblePainted', 'bounding-box'], appearance: ['none', 'auto', 'button', 'textfield', 'menulist-button', 'searchfield', 'slider-vertical'],
  width: ['stretch', '-webkit-fill-available', 'fit-content', 'fit-content(10em)', 'min-content', 'max-content', 'auto', '50vw', '10cqw', '100dvw', '5svw', '5lvw', '3vi', '3vb', '2vmin', '2vmax', '4cqi', '4cqmin', '1in', '1cm', '1mm', '4q', '1pt', '1pc', '2ex', '2ch', '2ic', '2cap', '1lh', '1rlh', '1rex', '1rch', '1rcap', '1ric'],
  height: ['stretch', 'fit-content', '100%', '100vh', '100dvh', '100svh', '100lvh', '10cqh', '10cqb'], 'min-width': ['auto', '0', 'min-content', 'fit-content'], 'max-width': ['none', 'max-content', '60ch', 'stretch'], 'max-height': ['none', '0'], 'flex-basis': ['auto', 'content', '0', '10%', 'max-content', 'fit-content'],
  flex: ['1', '1 1 0', 'none', 'auto', 'initial', '1 10px', '0 0 auto', '2 2', '1 1 0%', '1 content'], 'z-index': ['auto', '1', '-1', '2147483647', 'calc(1 + 1)'], order: ['1', '-1'], opacity: ['0.5', '50%', '2', '-1'], gap: ['10px', '10px 20px', 'normal', '5%'],
  inset: ['0', 'auto', '1px 2px 3px 4px', '0 auto', '10% 1em'], margin: ['0 auto', '-10px', '1px 2px 3px', '5%'], overflow: ['visible', 'hidden', 'clip', 'scroll', 'auto', 'hidden auto', 'clip visible', 'overlay'],
  'justify-content': ['center', 'space-between', 'flex-start', 'start', 'end', 'left', 'right', 'stretch', 'normal', 'safe center', 'unsafe end', 'space-evenly', 'baseline'], 'align-items': ['center', 'baseline', 'first baseline', 'last baseline', 'stretch', 'normal', 'self-start', 'safe center', 'flex-end', 'anchor-center'], 'justify-items': ['legacy', 'legacy center', 'left', 'center', 'normal', 'stretch'], 'place-items': ['center', 'start end', 'center stretch', 'baseline'], 'place-content': ['center', 'space-between center', 'baseline'], 'place-self': ['center', 'auto', 'end start'],
  'font-feature-settings': ['normal', '"tnum"', '"tnum", "zero" 1', '"liga" off', '"cv11", "ss03"', '"smcp"', '"kern" 0'], 'font-kerning': ['none', 'normal', 'auto'], 'font-variant-ligatures': ['none', 'normal', 'no-common-ligatures', 'discretionary-ligatures', 'no-contextual', 'historical-ligatures'], 'font-variant-caps': ['small-caps', 'all-small-caps', 'petite-caps', 'unicase', 'titling-caps', 'normal'],
  'font-optical-sizing': ['auto', 'none'], 'text-rendering': ['auto', 'optimizeLegibility', 'optimizeSpeed', 'geometricPrecision'], '-webkit-font-smoothing': ['auto', 'antialiased', 'subpixel-antialiased', 'none'],
}

/** What the kit lets through without looking at it, because css-tree's grammar is older. */
const COLOR_FUNCTIONS = [
  'color-mix(in srgb, red, blue)', 'color-mix(in oklch, red 20%, blue)', 'color-mix(in oklab, red, transparent 60%)', 'color-mix(in hsl longer hue, red, blue)', 'color-mix(in lch, red 20%, blue 30%)', 'color-mix(in srgb-linear, red, blue)', 'color-mix(in display-p3, red, blue)', 'color-mix(in lab, red, blue)', 'color-mix(in hwb, red, blue)', 'color-mix(in xyz, red, blue)', 'color-mix(in xyz-d50, red, blue)',
  'color-mix(in a98-rgb, red, blue)', 'color-mix(in prophoto-rgb, red, blue)', 'color-mix(in rec2020, red, blue)', 'color-mix(in oklch increasing hue, red, blue)', 'color-mix(in oklch decreasing hue, red, blue)', 'color-mix(in oklch shorter hue, red, blue)', 'color-mix(red, blue)', 'color-mix(in oklch, red, green, blue)', 'color-mix(in oklch, currentcolor 50%, transparent)', 'color-mix(in srgb, 30% red, blue)',
  'oklch(from red l c h)', 'oklch(from red calc(l + 0.1) c h / 50%)', 'oklch(from red l c calc(h + 180))', 'rgb(from red r g b / 0.5)', 'hsl(from red h s l)', 'hwb(from red h w b)', 'lab(from red l a b)', 'lch(from red l c h)', 'oklab(from red l a b)', 'color(from red srgb r g b)', 'color(from red display-p3 r g b / alpha)', 'oklch(from currentcolor l c h)', 'rgb(from red calc(r / 2) g b)', 'oklch(from red max(l, 0.7) min(c, 0.1) h)',
  'light-dark(red, blue)', 'light-dark(rgb(1 2 3), color-mix(in oklch, red, blue))', 'contrast-color(red)', 'contrast-color(#eee)', 'oklch(70% 0.1 200)', 'oklch(0.7 40% 200deg)', 'oklch(0.7 none none)', 'oklch(calc(0.5 + 0.1 * cos(45deg)) 0.1 200)', 'rgb(calc(100 + 20) 20 30)', 'hsl(calc(120 * 1deg) 50% 50%)', 'rgb(round(10.4) mod(300, 256) abs(-20))', 'color(display-p3 1 0.5 0)', 'color(srgb 0.1 0.2 0.3 / 40%)', 'color(xyz 0.1 0.2 0.3)',
  'device-cmyk(0 1 1 0)', 'if(style(--a: 1): red; else: blue)', 'if(media(width > 100px): red; else: blue)', 'if(supports(color: red): red; else: blue)', 'random(red, blue)', 'attr(data-c type(<color>), red)', 'env(x, red)',
]
const LENGTH_FUNCTIONS = [
  'calc(10px + 5%)', 'calc(10px * 2 / 3)', 'calc((1em + 2px) * 3)', 'calc(1px * pi)', 'calc(1px * e)', 'calc(infinity * 1px)', 'min(10px, 2em, 5%)', 'max(10px, 2em)', 'clamp(1px, 2em, 30px)', 'clamp(none, 2em, 30px)', 'round(10.4px, 1px)', 'round(up, 10.4px, 1px)', 'round(down, 10.4px, 1px)', 'round(to-zero, 10.4px, 4px)', 'round(nearest, 10.4px, 4px)', 'mod(18px, 5px)', 'rem(-18px, 5px)', 'abs(-10px)', 'calc(sign(-10px) * -3px)',
  'calc(sin(30deg) * 10px)', 'calc(cos(0.5turn) * -10px)', 'calc(tan(45deg) * 10px)', 'calc(atan2(1, 1) / 1deg * 1px)', 'calc(asin(0.5) / 1rad * 10px)', 'calc(acos(0.5) / 1rad * 10px)', 'calc(atan(1) / 1rad * 10px)', 'calc(pow(2, 3) * 1px)', 'calc(sqrt(16) * 1px)', 'hypot(3px, 4px)', 'calc(exp(1) * 1px)', 'calc(log(8, 2) * 1px)', 'calc(log(10) * 1px)',
  'env(safe-area-inset-top)', 'env(safe-area-inset-top, 10px)', 'calc(env(safe-area-inset-left) + 10px)', 'if(style(--a: 1): 10px; else: 20px)', 'if(media(width > 100px): 10px; else: 20px)', 'calc(sibling-index() * 10px)', 'calc(sibling-count() * 10px)', 'calc-size(auto, size)', 'calc-size(auto, size + 10px)', 'random(1px, 10px)', 'anchor-size(width)', 'attr(data-w px, 10px)', 'attr(data-w type(<length>), 10px)', 'calc(10px + calc(5px * 2))', 'calc(1px + min(2em, 3%))', 'calc(100% - (2 * 5px))', '-webkit-calc(10px + 5px)', 'calc(1rem + 1vw)',
  'progress(5px, 0px, 10px)', 'calc(progress(5px, 0px, 10px) * 10px)', 'interpolate(50%, 0: 1px, 1: 10px)',
]
const GRADIENTS = [
  'linear-gradient(in oklch, red, blue)', 'linear-gradient(to right in oklab, red, blue)', 'linear-gradient(in oklch longer hue, red, blue)', 'linear-gradient(in hsl increasing hue, red, blue)', 'linear-gradient(in hsl decreasing hue, red, blue)', 'linear-gradient(in srgb-linear, red, blue)', 'linear-gradient(45deg in display-p3, red, blue)', 'linear-gradient(in lab, red, blue)', 'linear-gradient(in lch, red, blue)', 'linear-gradient(in xyz, red, blue)', 'linear-gradient(in hwb, red, blue)', 'linear-gradient(in srgb, red, blue)',
  'radial-gradient(circle in oklch, red, blue)', 'conic-gradient(from 45deg at 10px 20px in oklch, red, blue)', 'conic-gradient(from 45deg, red, blue 90deg, red)', 'repeating-conic-gradient(red 0 10%, blue 0 20%)', 'repeating-radial-gradient(circle at center, red 0 10px, blue 0 20px)', 'linear-gradient(red, 30%, blue)', 'linear-gradient(red 10px 20px, blue)', 'linear-gradient(red)', 'linear-gradient(red calc(10% + 2px), blue)', 'linear-gradient(color-mix(in oklch, red, blue), transparent)',
  'linear-gradient(to top left, red, blue)', 'linear-gradient(0.25turn, red, blue)', 'linear-gradient(calc(45deg * 2), red, blue)', 'radial-gradient(closest-side, red, blue)', 'radial-gradient(farthest-side at 10% 20%, red, blue)', 'radial-gradient(closest-corner circle, red, blue)', 'radial-gradient(10px 20px at top, red, blue)', 'radial-gradient(10px, red, blue)', 'radial-gradient(50% 20%, red, blue)', 'radial-gradient(ellipse 10px 20px, red, blue)', 'conic-gradient(red 0deg 90deg, blue 90deg 180deg)', 'conic-gradient(red, 20%, blue)', 'image-set(linear-gradient(red, blue) 1x)', 'cross-fade(red 20%, blue)',
]
const EASINGS = ['linear(0, 0.5, 1)', 'linear(0, 0.25 25% 75%, 1)', 'linear(0 0%, 1.2 60%, 1)', 'linear(1)', 'linear(0, 1.1, 1), ease']
const NEWER = [
  ['color', COLOR_FUNCTIONS], ['background-color', COLOR_FUNCTIONS.slice(0, 6)], ['fill', COLOR_FUNCTIONS.slice(0, 4)], ['border-top-color', COLOR_FUNCTIONS.slice(0, 4)], ['accent-color', COLOR_FUNCTIONS.slice(0, 2)],
  ['width', LENGTH_FUNCTIONS], ['margin-left', LENGTH_FUNCTIONS.slice(0, 20)], ['top', [...LENGTH_FUNCTIONS.slice(0, 6), 'anchor(bottom)']], ['font-size', LENGTH_FUNCTIONS.slice(0, 12)], ['padding-top', LENGTH_FUNCTIONS.slice(0, 12)], ['letter-spacing', ['round(1.2px, 1px)', 'calc(1em * sin(30deg))']],
  ['background-image', GRADIENTS], ['mask-image', GRADIENTS.slice(0, 3)], ['background', GRADIENTS.slice(0, 3)], ['background-clip', ['text', 'border-area']], ['background-blend-mode', ['plus-darker', 'plus-lighter']], ['mix-blend-mode', ['plus-lighter', 'plus-darker']],
  ['transition-timing-function', EASINGS], ['animation-timing-function', EASINGS], ['transition', ['color 1s linear(0, 1.2, 1)', 'color calc(1s * 2)', 'color calc(sibling-index() * 0.1s)']],
  ['opacity', ['calc(1 - 0.2)', 'round(0.55, 0.1)', 'abs(-0.5)', 'env(x, 0.5)', 'calc(sin(90deg))', 'if(style(--a: 1): 1; else: 0.5)']], ['z-index', ['round(1.6)', 'calc(sibling-index())', 'abs(-3)']], ['rotate', ['atan2(1, 1)', 'asin(0.5)', 'calc(sin(0.5) * 90deg)', 'mod(400deg, 360deg)', 'round(44deg, 10deg)']], ['transform', ['rotate(atan2(1, 1))', 'translate(round(1.4px, 1px), abs(-2px))', 'scale(calc(1 + sin(0.5) * 0.1))', 'rotate(calc(sibling-index() * 10deg))']],
  ['line-height', ['round(1.52, 0.1)', 'calc(1 + abs(-0.5))']], ['order', ['sign(-3)']], ['flex-grow', ['abs(-2)', 'calc(1 / 3)']], ['border-radius', ['superellipse(2)', 'round(3.3px, 1px)']], ['height', ['stretch', 'calc-size(max-content, size * 2)']], ['clip-path', ['shape(from 0 0, line to 10px 10px, line to 0 10px, close)', 'inset(round(3.3px, 1px))']],
  ['content', ['"a" env(x, "b")', 'if(style(--a: 1): "x"; else: "y")']], ['scrollbar-color', ['color-mix(in oklch, red, blue) transparent']], ['box-shadow', ['0 0 10px color-mix(in oklch, red 50%, transparent)', '0 round(1.4px, 1px) 2px oklch(from red l c h)']], ['filter', ['drop-shadow(0 0 4px color-mix(in oklch, red, blue))', 'blur(abs(-4px))']],
  ['grid-template-columns', ['repeat(auto-fill, minmax(round(100.4px, 1px), 1fr))', 'calc(100% * sin(30deg)) 1fr']], ['aspect-ratio', ['calc(16 / 9)', 'round(1.5) / 1']], ['font-weight', ['calc(400 + 100)', 'round(449, 100)']], ['font-family', ['if(style(--a: 1): serif; else: Arial)']],
]

if (process.argv[1] && fileURLToPath(import.meta.url) === resolve(process.argv[1])) {
  const all = await kitValues(process.argv[2] && resolve(process.argv[2]))
  console.log(all.map(([name, value]) => `${name}: ${value}`).join('\n'))
}
