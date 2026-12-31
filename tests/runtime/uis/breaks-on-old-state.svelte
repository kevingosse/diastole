<!-- Can't deal with the view state of another UI. -->
<script lang="ts">
  let generation = $state(0), fresh = $state(true);
  if (generation) throw new Error("unexpected state: " + generation);
</script>

<h1>Fresh</h1>
