// Soundings: a music player drawn like a nautical depth chart. This file is the shell: window, layout, shortcuts.
import { keymap, mount, View, windowSize } from "nsh";
import { Window } from "nsh/desktop";
import { app } from "./host";
import { Course, courseShown } from "./Course";
import { Hero, Neatline } from "./Hero";
import { focusFilter, Library } from "./Library";
import { Sidebar } from "./Sidebar";
import { current, immersive, toggleImmersive, togglePlay } from "./store";
import { c, tide } from "./theme";

function App() {
  const typing = { when: "notEditing" } as const;
  keymap.bind("space", togglePlay, typing);
  keymap.bind("f", toggleImmersive, typing);
  keymap.bind("mod+right", app.next, typing);
  keymap.bind("mod+left", app.previous, typing);
  keymap.bind("right", () => app.seek(app.positionSec() + 10), typing);
  keymap.bind("left", () => app.seek(app.positionSec() - 10), typing);
  keymap.bind("l", () => { const t = current(); if (t) app.toggleLike(t.id); }, typing);
  keymap.bind("mod+f", focusFilter);

  return (
    <View class="flex-1 flex-row" style={{ backgroundColor: c.deep(), ...tide }}>
      <If when={!immersive()}><Sidebar width={windowSize().width < 1000 ? 198 : 212} /></If>
      <View class="flex-1">
        <Hero />
        <Neatline />
        <If when={!immersive()}>
          <View class="flex-1 flex-row">
            <Library />
            <If when={courseShown()}><Course /></If>
          </View>
        </If>
      </View>
    </View>
  );
}

mount(() => (
  <Window id="main" title="Soundings" defaultSize={{ width: 1200, height: 800 }} minSize={{ width: 900, height: 600 }} titleBar={{ style: "hidden", height: 40 }}>
    <App />
  </Window>
));
