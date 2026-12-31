// Loses its whole content when somebody clicks the button. The client in dia.js notices and says so.
"use strict";
dia.run({ mount() { document.getElementById("button").onclick = () => document.body.replaceChildren(); } });
