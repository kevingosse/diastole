// When a canvas may rest. Both variants of `paint` share this.

/** A canvas that stayed the same for this long rests, unless the UI says itself when it moves. */
export const STILL_MS = 1000;
/** After that it looks this often whether it would be different. */
export const LOOK_MS = 100;

/** A drawing that throws dice may look different any time, so it never rests. */
export const dice = { thrown: 0 };
const random = Math.random;
Math.random = () => { dice.thrown++; return random(); };
