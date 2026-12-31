// Needs 150 ms for every click. Clicks that come faster have to wait.
"use strict";
dia.run({
  mount() {
    document.getElementById("button").onclick = () => {
      dia.call("next");
      for (const end = performance.now() + 150; performance.now() < end;);
    };
  },
  keep: () => ({}),
});
