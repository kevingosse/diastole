<!-- Makes mistakes that don't stop it: in a timer, in a promise, in an event handler. -->
<script lang="ts">
  import { app } from "host";
  let clicks = $state(0);
  const mistake = (where: string) => { throw new Error("a mistake in " + where); };
  setTimeout(() => mistake("a timer"), 50);
  setTimeout(async () => mistake("a promise"), 100);
</script>

<button onclick={() => { clicks++; mistake("a click"); }}>{clicks} clicks, {app.positionSec} s</button>

<style>
  button { width: 200px; height: 100px; background: #205080; color: white; }
</style>
