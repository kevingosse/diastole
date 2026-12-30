// An easy mistake: an endless loop with a log line in it.
"use strict";
dia.run({ mount() { for (let i = 0; ; i++) dia.log("info", "still waiting, " + i); } });
