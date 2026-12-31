// What the native tests offer to a UI. The same as kContract in native/runtime_tests.cpp.
export interface Item {
  id: number;
  on: boolean;
}

export interface App {
  /** What the probe should do, as JSON. */
  readonly order: string;
  readonly counter: number;
  readonly items: Item[];
  /** @length 64 */
  readonly wave: Float32Array;
  report(text: string): void;
  add(a: number, b: number): Promise<number>;
}
