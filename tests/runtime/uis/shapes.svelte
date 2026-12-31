<!-- SVG that agents write and the test pages of the engine don't have, for scenarios/shapes.mjs. -->
<svg viewBox="0 0 600 400">
  <!-- pathLength: a ring that is 42 of 100 full, made in every way there is. No pattern starts again right at the end,
       because there rounding alone decides whether one more dot is drawn. -->
  <circle cx="60" cy="60" r="40" class="back" />
  <circle cx="60" cy="60" r="40" pathLength="100" stroke-dasharray="100" stroke-dashoffset="58" transform="rotate(-90 60 60)" />
  <path d="M 160 20 A 40 40 0 1 1 159.9 20" pathLength="100" stroke-dasharray="42 60" />
  <rect x="220" y="20" width="80" height="80" rx="20" pathLength="100" stroke-dasharray="42 60" />
  <line x1="340" y1="60" x2="560" y2="60" pathLength="100" stroke-dasharray="42 60" />
  <ellipse cx="80" cy="160" rx="60" ry="30" pathLength="100" stroke-dasharray="42 60" />
  <polyline points="180,190 220,130 260,190 300,130" pathLength="10" stroke-dasharray="1 0.9" />
  <!-- CSS wins over the attributes, and the length still counts -->
  <circle cx="380" cy="160" r="40" pathLength="1" class="css" />
  <!-- 0 makes every dash endless, a negative one doesn't count, and without dashes nothing changes -->
  <line x1="440" y1="130" x2="560" y2="130" pathLength="0" stroke-dasharray="5 5" />
  <line x1="440" y1="160" x2="560" y2="160" pathLength="-1" stroke-dasharray="20 10" />
  <line x1="440" y1="190" x2="560" y2="190" pathLength="7" />
  <!-- scaled, and with round ends -->
  <g transform="translate(20 240) scale(1.5)"><path d="M 10 60 C 40 0 80 100 120 20" pathLength="100" stroke-dasharray="10 14" stroke-linecap="round" /></g>
</svg>

<style>
  :global(body) { background: #101018; }
  svg { width: 1200px; height: 800px; fill: none; stroke: #40d0a0; stroke-width: 10; }
  .back { stroke: #303048; }
  .css { stroke-dasharray: 0.6 0.4; stroke-dashoffset: -0.2; stroke: #f0a040; }
</style>
