# Report website

The ECE 4760 final report for Pat Pat, as one web page. Live at https://ninaa26.github.io/pat-pat-satellite/ (public,
served from the `gh-pages` branch).

| File | What |
| --- | --- |
| `page.html` | The page. Edit this. |
| `assets/` | Styles (`mac.css` is the ninadrummond.com System 7 design, `patpat.css` adds to it), scripts, pictures |
| `assets/patpat.js` | The interactive parts: the OLED face (a port of `satellite/src/eyes.c`), the pointing simulator (a port of `pointing_step()` from `satellite/src/pointing.c`), the wing tracker (`wings.c`), the sun-sensor and momentum widgets |
| `assets/logplot.js` | Plots a `log on` CSV pasted into the Results section |
| `build.py` | Puts the page, the assets and the firmware listings (read from this repo) into one folder |

## Build and look at it

```bash
python3 website/build.py
python3 -m http.server 8879 --directory website/_site
```

Then open http://localhost:8879. `_site/` is not committed.

## Hand in

The course wants one folder named after the group's netids, file names of letters, digits and underscores only, and
relative links. `build.py` checks all three and fails if one is broken.

```bash
python3 website/build.py ~/Desktop/netid1_netid2_netid3
```

Zip that folder and upload it.

## Publish to GitHub Pages

```bash
python3 website/build.py
git worktree add /tmp/patpat-pages gh-pages
rsync -a --delete --exclude .git --exclude .nojekyll website/_site/ /tmp/patpat-pages/
git -C /tmp/patpat-pages add -A && git -C /tmp/patpat-pages commit -m "Update the site" && git -C /tmp/patpat-pages push
git worktree remove /tmp/patpat-pages
```

## Still to fill in

Yellow dashed boxes (`class="fill"`) are for the group: netids, names, costs, measured results, the video, the task
split and the AI prompt log. Nothing in them has been measured. Appendix A's two permission sentences say "approves";
the group has to agree to both.
