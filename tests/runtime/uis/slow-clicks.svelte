<script lang="ts">
  import { app } from "host";
  // Needs 150 ms for every click. Clicks that come faster have to wait.
  function next() {
    app.next();
    for (const end = performance.now() + 150; performance.now() < end;);
  }
</script>

<button onclick={next}>Next</button>

<style>
  button { width: 300px; height: 200px; background: #205080; color: white; }
</style>
