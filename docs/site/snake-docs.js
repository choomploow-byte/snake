(function () {
  const sections = Array.from(document.querySelectorAll("section[data-title]"));
  const toc = document.getElementById("toc");
  const search = document.getElementById("search");

  sections.forEach((section, index) => {
    const id = "section-" + index;
    section.id = id;
    const link = document.createElement("a");
    link.href = "#" + id;
    link.textContent = section.dataset.title;
    toc.appendChild(link);
  });

  function applySearch() {
    const query = search.value.trim().toLowerCase();
    sections.forEach(section => {
      const haystack = (section.dataset.title + " " + section.textContent).toLowerCase();
      section.hidden = query.length > 0 && !haystack.includes(query);
    });
  }

  search.addEventListener("input", applySearch);
})();
