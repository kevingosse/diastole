// Svelte's compiler, which here also knows `bind:scrollTop` and `bind:scrollLeft`. The kit pins Svelte's version.
import { compile, compileModule, parse } from "svelte/compiler";
import { binding_properties } from "../node_modules/svelte/src/compiler/phases/bindings.js";

for (const name of ["scrollTop", "scrollLeft"]) binding_properties[name] = { event: "scroll", bidirectional: true, omit_in_ssr: true };

export { compile, compileModule, parse };
