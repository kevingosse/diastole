// Can't deal with the view state of another UI.
"use strict";
dia.run({
  mount(state) {
    if (state) throw new Error("unexpected state: " + Object.keys(state));
  },
  keep: () => ({ fresh: true }),
});
