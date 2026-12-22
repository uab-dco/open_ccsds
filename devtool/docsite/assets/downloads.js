/* The download links of the latest release at the top of each tools page: one button per archive of
   the standard (binaries per architecture, source package) and the checksums. Without the answer of
   GitHub the box keeps its link to the page of the latest release. */
(function () {
  var boxes = document.querySelectorAll(".downloads");
  if (!boxes.length) { return; }
  var key = "release:latest";

  function label(name) {
    if (name.indexOf("-linux-x86_64") >= 0) { return ["1", "Linux x86_64"]; }
    if (name.indexOf("-linux-aarch64") >= 0) { return ["2", "Linux aarch64"]; }
    return ["3", "Source package"];
  }

  function button(text, url) {
    var link = document.createElement("a");
    link.className = "download";
    link.href = url;
    link.textContent = text;
    return link;
  }

  function render(release) {
    boxes.forEach(function (box) {
      var prefix = "openccsds-" + box.dataset.standard + "-";
      var archives = release.assets.filter(function (a) { return a.name.indexOf(prefix) === 0; });
      if (!archives.length) { return; }
      archives.sort(function (a, b) { return label(a.name)[0] < label(b.name)[0] ? -1 : 1; });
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
        sessionStorage.setItem(key, JSON.stringify({ tag_name: release.tag_name, assets: release.assets.map(function (a) {
          return { name: a.name, browser_download_url: a.browser_download_url };
        }) }));
        render(release);
      }
    })
    .catch(function () {});
})();
