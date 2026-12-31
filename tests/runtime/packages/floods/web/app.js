// Works, but never stops talking once it's on screen.
"use strict";
dia.run({ mount() {} });
dia.onshown = () => setInterval(() => { for (let i = 0; i < 2000; i++) dia.call("setVolume", i / 2000); }, 1);
