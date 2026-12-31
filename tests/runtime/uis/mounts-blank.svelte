<!-- Works, but nobody can see it. -->
<script lang="ts">
  import { app } from "host";
</script>

{#if app.volume > 1}<h1>Never seen</h1>{/if}
