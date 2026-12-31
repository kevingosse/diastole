<!-- Lines under, through and over text: browsers interrupt them where letters cross them. For scenarios/lines.mjs, which
     compares cell by cell. -->
<script lang="ts">
  const styles = ["solid", "dashed", "dotted", "double", "wavy"];
</script>

<main>
  {#each styles as style}
    <p style="font-size: 16px; text-decoration: underline {style}">jumpy (gig), quay</p>
    <p style="font-size: 24px; text-decoration: underline {style} #d33">quirky yaks</p>
    <p style="font-size: 24px; text-decoration: underline {style} #d33 3px">quirky yaks</p>
    <p style="font-size: 24px; text-decoration: line-through {style} #d33">quirky yaks</p>
    <p style="font-size: 24px; text-decoration: overline {style} #d33">ÅÊlft yaks</p>
    <p style="font-size: 20px; text-decoration: underline {style} #d33; scale: 1.3">gypsy (2)</p>
    <p style="font-size: 20px; text-decoration: underline {style} #d33; rotate: 20deg">gypsy (2)</p>
  {/each}

  <p style="font-size: 24px; text-decoration: underline; text-underline-offset: 6px">quirky yaks</p>
  <p style="font-size: 24px; text-decoration: underline; text-underline-offset: 0; letter-spacing: 3px">jpgqy</p>
  <p style="font: 400 26px/1 Georgia, serif; text-decoration: underline 1px">Egypt, Ω; j</p>
  <p style="font: 800 30px/1 'Segoe UI'; text-decoration: underline #d33 5px; text-underline-offset: -4px">gypsy</p>
  <p style="font-size: 15px">Read <a href="#x">the galaxy page</a> or the <u>rest, gently</u>, my <s>good judge</s> friend</p>
  <p style="font-size: 20px; text-decoration: underline; text-shadow: 0 2px 3px #0008">foggy eye</p>
  <p style="font-size: 13px; text-decoration: underline">tiny, gray and foggy, quickly jumping by</p>

  <p style="font-size: 24px; text-decoration: underline; color: #d338">quirky yaks</p>
  <p style="font-size: 24px; text-decoration: underline overline line-through">quirky yaks</p>
  <p style="font-size: 24px; text-decoration: underline"><span style="color: #26d">quirky</span> yaks</p>
  <p style="font-size: 24px; text-decoration: underline #d33"><span style="font-size: 14px">quirky</span> yaks</p>
  <p style="font-size: 24px; text-decoration: underline; -webkit-text-stroke: 1px #26d; color: #fff">gypsy</p>
  <p class="cut" style="font-size: 34px">Haggis ag</p>

  <p class="cut" style="font-size: 34px; scale: 0.8; rotate: 10deg">Haggis ag</p>
  <p class="cut" style="font-size: 34px; line-height: 40px; border-radius: 0 20px 20px 0; width: 80px">Haggis</p>
  <p class="cut" style="font-size: 28px; line-height: 40px; text-shadow: 3px 3px 0 #0a08">Haggis</p>
  <p style="font-size: 24px; text-decoration: underline wavy #d33; text-shadow: 6px 9px 0 #28d, 3px 5px 0 #2a4">gypsy</p>
  <p style="font-size: 24px; text-decoration: underline dashed #d33; text-shadow: 6px 9px 0 #28d">gypsy</p>
  <p style="font-size: 24px; text-decoration: line-through 4px #d33; text-shadow: 0 12px 4px #28d">gypsy</p>
  <p style="font-size: 24px; text-decoration: underline 4px #d33">a/b_g\ 漢字</p>
</main>

<style>
  :global(body) { background: #eef1f4; overflow: hidden; color: #123; }
  main { display: grid; grid-template-columns: repeat(7, 170px); grid-auto-rows: 98px; }
  p { margin: 14px 8px; font: 16px "Segoe UI"; width: 140px; align-self: start; }
  a { color: #26d; }
  .cut { background: linear-gradient(90deg, #f43, #26d); background-clip: text; color: transparent; font-weight: 800; line-height: 26px; width: 120px; white-space: nowrap; }
</style>
