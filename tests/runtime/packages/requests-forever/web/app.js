// Never comes back from mounting either, and keeps the browser process so busy that no other UI gets through.
"use strict";
dia.run({ mount() { for (;;) fetch("app.js").catch(() => {}); } });
