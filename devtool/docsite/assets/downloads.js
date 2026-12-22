/* The download links of the latest release at the top of each tools page: one button per archive of
   the standard (binaries per platform, source package) and the checksums; and the link to the page
   of the latest release on the Standards page. Without the answer of GitHub they keep their link to
   the releases page. */
(function () {
  var boxes = document.querySelectorAll(".downloads");
  var links = document.querySelectorAll(".latest-release a");
  if (!boxes.length && !links.length) { return; }
  var key = "release:latest2";

  var platforms = [
    ["-linux-x86_64", "Linux x86_64"],
    ["-linux-aarch64", "Linux aarch64"],
    ["-linux-riscv64", "Linux RISC-V 64"],
    ["-linux-armv7hf", "Linux ARMv7"],
    ["-linux-powerpc", "Linux PowerPC"],
    ["-macos-arm64", "macOS arm64"],
    ["-macos-x86_64", "macOS x86_64"],
    ["-windows-x86_64", "Windows x86_64"]
  ];

  /* Position and text of the button of an archive; the source package comes last. */
  function label(name) {
    for (var i = 0; i < platforms.length; i++) {
      if (name.indexOf(platforms[i][0]) >= 0) { return [i, platforms[i][1]]; }
    }
    return [platforms.length, "Source package"];
  }

  function button(text, url) {
    var link = document.createElement("a");
    link.className = "download";
    link.href = url;
    link.textContent = text;
    return link;
  }

  function render(release) {
    links.forEach(function (link) {
      link.textContent = "Latest release " + release.tag_name;
      link.href = release.html_url;
    });
    boxes.forEach(function (box) {
      var prefix = "openccsds-" + box.dataset.standard + "-";
      var archives = release.assets.filter(function (a) { return a.name.indexOf(prefix) === 0; });
      if (!archives.length) { return; }
      archives.sort(function (a, b) { return label(a.name)[0] - label(b.name)[0]; });
      var checksums = release.assets.filter(function (a) { return a.name === "SHA256SUMS"; });
      var title = document.createElement("span");
      title.className = "downloads__title";
      title.textContent = "Latest release " + release.tag_name + ": ";
      box.textContent = "";
      box.appendChild(title);
      archives.forEach(function (a) { box.appendChild(button(label(a.name)[1], a.browser_download_url)); });
      if (checksums.length) { box.appendChild(button("Checksums", checksums[0].browser_download_url)); }
    });
  }

  var cached = sessionStorage.getItem(key);
  if (cached) { render(JSON.parse(cached)); return; }
  fetch("https://api.github.com/repos/uab-dco/open_ccsds/releases/latest")
    .then(function (r) { return r.ok ? r.json() : null; })
    .then(function (release) {
      if (release && release.assets) {
        sessionStorage.setItem(key, JSON.stringify({ tag_name: release.tag_name, html_url: release.html_url, assets: release.assets.map(function (a) {
          return { name: a.name, browser_download_url: a.browser_download_url };
        }) }));
        render(release);
      }
    })
    .catch(function () {});
})();
