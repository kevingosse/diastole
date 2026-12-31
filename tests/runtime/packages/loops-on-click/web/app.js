// Works, until somebody clicks the button.
"use strict";
dia.run({
  mount() { document.getElementById("button").onclick = () => { for (;;); }; },
  keep: () => ({ clicks: 0 }),
});
