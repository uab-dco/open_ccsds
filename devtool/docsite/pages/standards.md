# Standards

openCCSDS implements the CCSDS Blue Books for data compression listed below. Pick the standard that fits your data and start from its overview, its command-line tools or its source package. Here is what you get:

- All five CCSDS data compression standards: general-purpose data, images, multispectral and
  hyperspectral images, and housekeeping data
- For each one: a C++23 library over a C++17 HLS core, a command-line compressor and decompressor,
  and documentation
- Each one can be distributed on its own, as a source package with the shared code that it needs

The code is available on GitHub, in the [uab-dco/open_ccsds](https://github.com/uab-dco/open_ccsds)
repository, under the Apache-2.0 or BSD-3-Clause license, at your option. Releases are tagged
there, starting with 1.0.0.

<p class="latest-release"><a class="download" href="https://github.com/uab-dco/open_ccsds/releases/latest">Latest release</a></p>

<p class="ci-badges">
  <a class="ci" data-workflow="ccsds121x0b3.yml" href="https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds121x0b3.yml">121.0-B-3</a>
  <a class="ci" data-workflow="ccsds122x0b2.yml" href="https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x0b2.yml">122.0-B-2</a>
  <a class="ci" data-workflow="ccsds122x1b1.yml" href="https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds122x1b1.yml">122.1-B-1</a>
  <a class="ci" data-workflow="ccsds123x0b2.yml" href="https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds123x0b2.yml">123.0-B-2</a>
  <a class="ci" data-workflow="ccsds124x0b1.yml" href="https://github.com/uab-dco/open_ccsds/actions/workflows/ccsds124x0b1.yml">124.0-B-1</a>
</p>
<script>
/* Each button turns green or red with the last finished run of its workflow on main; it stays
   grey when GitHub cannot say. */
document.querySelectorAll(".ci-badges .ci").forEach(function (button) {
  var url = "https://api.github.com/repos/uab-dco/open_ccsds/actions/workflows/" +
    button.dataset.workflow + "/runs?branch=main&status=completed&per_page=1";
  var key = "ci:" + button.dataset.workflow, cached = sessionStorage.getItem(key);
  function show(conclusion) {
    if (conclusion) { button.classList.add(conclusion === "success" ? "ok" : "fail"); }
  }
  if (cached !== null) { show(cached); return; }
  fetch(url).then(function (r) { return r.ok ? r.json() : null; }).then(function (data) {
    var run = data && data.workflow_runs && data.workflow_runs[0];
    if (run) { sessionStorage.setItem(key, run.conclusion); show(run.conclusion); }
  }).catch(function () {});
});
</script>

## General-purpose data

<div class="std" markdown>

**CCSDS 121.0-B-3**{ .num }
Lossless data compression

Unit-delay preprocessor, adaptive entropy coder with every code option, file format and packets.

[Compressor and decompressor](ccsds121x0b3/tools.md#download){ .act .primary }
[Documentation](ccsds121x0b3/architecture.md){ .act }
[Source](https://github.com/uab-dco/open_ccsds/tree/main/ccsds121x0b3){ .act }
{ .actions }

Standard: [Blue Book](https://ccsds.org/Pubs/121x0b3.pdf) · [Green Book](https://ccsds.org/Pubs/120x0g4.pdf)

</div>

## Images

<div class="std" markdown>

**CCSDS 122.0-B-2**{ .num }
Image data compression

Integer and floating-point 2-D wavelet transforms, bit-plane encoder, rate limits and segment decoder.

[Compressor and decompressor](ccsds122x0b2/tools.md#download){ .act .primary }
[Documentation](ccsds122x0b2/architecture.md){ .act }
[Source](https://github.com/uab-dco/open_ccsds/tree/main/ccsds122x0b2){ .act }
{ .actions }

Standard: [Blue Book](https://ccsds.org/Pubs/122x0b2e1.pdf) · [Green Book](https://ccsds.org/Pubs/120x1g3.pdf)

</div>

## Multispectral and hyperspectral images

<div class="std" markdown>

**CCSDS 122.1-B-1**{ .num }
Spectral preprocessing transform

Identity, integer wavelet, pairwise orthogonal and affine transforms, coupled to the 2-D coder of 122.0-B-2.

[Compressor and decompressor](ccsds122x1b1/tools.md#download){ .act .primary }
[Documentation](ccsds122x1b1/architecture.md){ .act }
[Source](https://github.com/uab-dco/open_ccsds/tree/main/ccsds122x1b1){ .act }
{ .actions }

Standard: [Blue Book](https://ccsds.org/Pubs/122x1b1e1.pdf) · [Green Book](https://ccsds.org/Pubs/120x3g1.pdf)

</div>

<div class="std" markdown>

**CCSDS 123.0-B-2**{ .num }
Lossless and near-lossless compression

Predictor and the sample-adaptive, hybrid and block-adaptive coders.

[Compressor and decompressor](ccsds123x0b2/tools.md#download){ .act .primary }
[Documentation](ccsds123x0b2/architecture.md){ .act }
[Source](https://github.com/uab-dco/open_ccsds/tree/main/ccsds123x0b2){ .act }
{ .actions }

Standard: [Blue Book](https://ccsds.org/Pubs/123x0b2e2c3.pdf) · [Green Book](https://ccsds.org/Pubs/120x2g2.pdf)

</div>

## Housekeeping data

<div class="std" markdown>

**CCSDS 124.0-B-1**{ .num }
Fixed-length housekeeping data

Robust compressor and decompressor of its output vectors.

[Compressor and decompressor](ccsds124x0b1/tools.md#download){ .act .primary }
[Documentation](ccsds124x0b1/architecture.md){ .act }
[Source](https://github.com/uab-dco/open_ccsds/tree/main/ccsds124x0b1){ .act }
{ .actions }

Standard: [Blue Book](https://ccsds.org/Pubs/124x0b1.pdf)

</div>

## Reuse and extend

- [Use the libraries in your project](usage.md), with an [example per standard](examples.md)
- Reuse the [shared bit I/O](reuse-bitio.md) or an [HLS core](reuse-core.md), or [add a project](new-project.md)
