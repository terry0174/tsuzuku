# Tsuzuku User Guide

[正體中文](USER_GUIDE.zh-TW.md)

Tsuzuku is a viewer for manga and pictures: open a folder or an archive, find the volume you want among its thumbnails, and read it one page, two pages, or one long scroll at a time.

- [Installing](#installing)
- [Opening manga](#opening-manga)
- [The three modes](#the-three-modes)
- [The bars](#the-bars)
- [The folder tree](#the-folder-tree)
- [Bookmarks and reading history](#bookmarks-and-reading-history)
- [Keyboard shortcuts](#keyboard-shortcuts)
- [The mouse](#the-mouse)
- [Settings](#settings)
- [Where the data is kept](#where-the-data-is-kept)
- [Reporting a problem](#reporting-a-problem)
- [Questions](#questions)

## Installing

Download it from the [Releases on GitHub](https://github.com/terry0174/tsuzuku/releases).

### Windows

Windows 10 (1809 or later) or Windows 11, 64-bit.

**The installer** (`Tsuzuku-<version>-windows-x64-setup.exe`):

- At the start, choose to install for you only (no administrator needed) or for all users
- Tick the files to open with Tsuzuku: pictures and comic archives (`.cbz`, `.cbr`, `.cb7`, `.cbt`) are ticked; other archives (`.zip`, `.rar`, `.7z`, `.tar`) are not, so as not to take them from your archive program. Also "Open with Tsuzuku" in the context menu of folders
- Windows lets no program make itself the default for a type: the types you tick show Tsuzuku in "Open with" and in Settings → Apps → Default apps, where you choose
- In Windows 11's context menu, "Open with Tsuzuku" is under "Show more options"
- To update, run the newer installer; Tsuzuku is closed first if it runs
- To uninstall: Settings → Apps (close Tsuzuku first: while it is open, the uninstaller asks you to). Your settings, bookmarks and reading history stay (see [Where the data is kept](#where-the-data-is-kept))

**The portable version** (`Tsuzuku-<version>-windows-x64-portable.zip`): unzip it anywhere (a USB drive, for example) and run `tsuzuku.exe` in it. Its settings and data stay in the `data` folder beside it, nothing on the computer; delete `portable.ini` to use the system's usual places instead.

The first time you run a downloaded file, Windows may say "Windows protected your PC": Tsuzuku is not code-signed yet. Click "More info", then "Run anyway". It asks again for each new version, which is a new program to it.

On Windows 11 with Smart App Control on, Windows blocks the programs that are not signed, without "Run anyway": Tsuzuku runs only with it off (Windows Security → App & browser control → Smart App Control settings). Read what Microsoft says of it before you turn it off.

On a Windows 11 PC with an ARM processor, the x64 version runs by emulation.

### Linux

Download `Tsuzuku-<version>-x86_64.AppImage`, make it executable and run it:

```bash
chmod +x Tsuzuku-*-x86_64.AppImage
./Tsuzuku-*-x86_64.AppImage
```

- It needs glibc 2.35 or later: Ubuntu 22.04, Debian 12 and later, and recent Fedora, Arch and others. Qt and the other libraries are in the AppImage: nothing else to install, not libfuse2 either
- RHEL 9 and the distributions built from it have glibc 2.34: it does not run there
- It runs with FUSE 3, as AppImages do, which desktops have (the `fuse3` package). Without FUSE (in a container, for example), run it with `--appimage-extract-and-run`
- There is no version for ARM processors
- It works on X11 and Wayland
- To have it in the applications menu and open files with it from the file manager, use an AppImage integration tool, such as Gear Lever or AppImageLauncher

### Checking the files

The release workflow on GitHub attests each file it builds. With the [GitHub CLI](https://cli.github.com/), this checks that a file you downloaded was built for that version's release, from the commit of its tag:

```bash
gh attestation verify Tsuzuku-<version>-x86_64.AppImage -R terry0174/tsuzuku --source-ref refs/tags/v<version>
```

The release's `SHA256SUMS.txt` lists the SHA-256 sums of its files too.

## Opening manga

- In Explorer, right-click a folder and choose "Open with Tsuzuku", or open a picture or archive with "Open with" → Tsuzuku
- Drag files or folders onto the window
- File → Open File (Ctrl+O), File → Open Folder (Ctrl+Shift+O)
- Type a path in the location field of the toolbar (Ctrl+L or Alt+D goes there) and press Enter; a path inside an archive works too
- From the command line: `tsuzuku <path>`; `--help` lists the options and `--version` gives the version (on Linux in the terminal, on Windows in a dialog)
- Started without a path, it opens what Settings → General → At startup says: the last folder in the thumbnail mode (the default), the last location and mode (back at the page and in the mode it was closed in; in the thumbnail mode, with the item selected then), or the welcome screen. When the last location cannot be opened (an external drive not connected), the welcome screen shows, and the bottom right says so

**The welcome screen**: shown with nothing open: Open Folder and Open File, the 10 volumes read last (click one to go back to its page, in its mode), the reading history manager, and links to this User Guide, the keyboard shortcuts and the settings. Tab goes through them, Enter opens.

A folder or archive with pictures opens in the preview mode at its first page; one without pictures (a folder of volumes, say) in the thumbnail mode. A picture opens at that picture, among the others of its folder. Which mode they open in can be changed in Settings → General.

When Tsuzuku already runs, what you open goes to its window instead of a new one.

**Formats**:

- Pictures: JPEG, PNG, GIF, WebP, AVIF, JPEG XL, TIFF, BMP. Animated GIF, WebP, AVIF and JPEG XL play
- Archives: ZIP (`.zip`, `.cbz`), RAR (`.rar`, `.cbr`, RAR5 included), 7z (`.7z`, `.cb7`), TAR (`.tar`, `.cbt`, compressed with gzip, xz and others too). Archives with a password and split RAR archives are not supported
- Japanese, Chinese and Korean file names in archives are decoded by guessing their encoding; when the guess is wrong, choose it with File Name Encoding in the context menu of the thumbnail
- Files are recognized by their content: one with the wrong extension (a `.cbz` that is a RAR archive) still opens

## The three modes

Press 1, 2 and 3 to switch: **1** the thumbnail mode, **2** the preview mode, **3** the reading mode (also in the View menu, and the three buttons at the right end of the toolbar, the mode shown pressed).

Every scroll bar (of the thumbnails, the pages, the folder tree, the lists and the windows) is drawn over what it scrolls, taking no room: a thin bar shows while you scroll, and a wider one when the mouse comes to the edge; drag it, or click its track to go there at once. They fade out a moment after. With the mouse on a scroll bar, the wheel scrolls the content as ever.

### Thumbnail mode

Browse as in a file manager: folders and archives show their covers (a picture named `cover`, or else `folder`, or else their first picture), and the one you read last shows the page you reached (a green check once read to the end); opened from the thumbnails, it goes on at that page (in the mode Open Folder is set to; in the thumbnails, that page is selected), or from the first page once read to the end. The cells share the width of the window among them.

- Double-click or Enter opens; Backspace goes up a level; Alt+← and Alt+→ go back and forward
- Thumbnail size: Ctrl+=, Ctrl+- or Ctrl+wheel
- Sort: View → Sort By: name (with Natural Sort: 1, 2, 10; with it off, character by character: 10 before 2), date modified or size, also reversed. Names compare by the rules of the system, so Windows and Linux may order punctuation and full-width characters differently
- Search: Ctrl+F shows only the items whose names match (ignoring case, and full-width against half-width characters). Enter goes back to the items; ↑ and ↓ in the search bar bring back the texts searched for before (kept once typing pauses for a second, on Enter, when a result is opened or the field is left; Settings → Thumbnail Mode clears them). The ⋯ button beside the text shows the search conditions: the kind (all, pictures, folders and archives), the subfolders too, and leaving out the folders without pictures (only those with pictures of their own show: not those with subfolders, archives or cover pictures only); hidden, the ⋯ is lit while a condition is changed
- Searching the subfolders: the items found anywhere below, as far down as Settings → Thumbnail Mode says (5 levels at first; at most 100,000 items are looked at, only the folders and archives when you search for those; when the search stops there, the status bar says so, and so does the message when nothing is found). Archives are matched by their names, not opened. The results are grouped by folder: click a header to fold or unfold its group, right-click it for more; View → Group By → Path (or the empty space's context menu; shown with the results only) groups them or not, and Expand All and Collapse All below it show while they are grouped. Opening a picture shows the pages of its folder; Esc, Alt+← or Backspace returns to the results. Back returns to the results as you left them; F5 searches again
- Going through the search results: once a folder or archive is opened from the results, Alt+↓ and Alt+↑ (and turning past the last page) go to the next and previous result, in their order; the tag at the left of the location field says which (for example "特典 2 / 15"). Click the tag, or press Backspace, to return to the results; its × goes back to the folders beside. A search of the folder alone works too
- Hidden files and folders: listed, drawn faint with a mark, when Settings → Thumbnail Mode → Hidden items says so
- Alt+↓ and Alt+↑ go to the next and previous folder or archive beside this one
- Files: copy (Ctrl+C), cut (Ctrl+X), paste (Ctrl+V), move to the Recycle Bin (Delete), rename (F2), new folder (Ctrl+Shift+N), undo (Ctrl+Z; in the preview and the reading mode too, but not what would change the pages you are viewing; what it undid shows at the bottom right), redo (Ctrl+Y or Ctrl+Shift+Z, Edit → Redo: does again what was undone, as undoing does; pages deleted in the preview or the reading mode can be put back there, but deleting them again (redo) needs the thumbnail mode. The item must still be as it was undone, or it is removed from the redo list; a new file operation takes it away). When nothing of an operation can be undone (no Recycle Bin on some network and USB drives), the dialog can remove it from the undo list, so that the ones before it can be undone; what it made stays, to delete yourself. Drag thumbnails onto a folder among them to move them, or onto the bookmarks bar to bookmark them; onto a folder of the folder tree to move them there (see [The folder tree](#the-folder-tree))

### Preview mode

One page, or two side by side, at a time.

- **Turning pages**: → next page, ← previous page, PageDown and PageUp too; Space, the mouse wheel; a click on the half of the page the reading goes to turns forward, on the other half back: right to left, the left half (see [The mouse](#the-mouse)); the cursor is an arrow towards that side, with a book beside it where a click goes to another folder, and a bar at its head where it goes back to the first page (At the last page: Back to the First Page); turning pages with the keys hides it until the mouse moves; Home and End go to the first and last page. Settings → Preview Mode → Page turn direction can make ← the next page (Right to Left), or follow the reading direction as a book's pages turn (right to left, the left page is turned over to the right: → is the next page); the other keys turn the same way whatever the reading direction
- **The next volume**: turning past the last page goes on to the next folder or archive beside this one (or back to the first page, or nowhere, as set in the settings); Alt+↓ and Alt+↑ go there at once
- **Back past the first page**: turning back from the first page goes to the previous folder or archive when turning past the last page goes on to the next one, at its first page, or at its last as set in Settings → Viewing → Back from the first page. Alt+↑ and Go → Previous Folder open its first page
- **Going to a page**: drag the page slider at the bottom, which shows the pages around; or press Ctrl+G, type the page number and press Enter, or click one of the thumbnails shown (or its page number) to go there. With Ctrl+G, the wheel moves a page a step (a touchpad: swipe sideways; the wheel tilted, a page a step), the thumbnails can be dragged sideways, and the slider dragged stays where you let it go: nothing is gone to until Enter or a click on a thumbnail
- **Display mode** (M, or View → Display Mode): fit to window, fit to width, fit to height, original size, or a size of your own. Ctrl+= and Ctrl+- zoom, Ctrl+0 fits to the window, Ctrl+1 shows the original size. The display mode button on the toolbar and the context menu have the same menu, with the two pages, the reading direction and auto-rotate too. Shrink Only, Never Enlarge keeps the fitting modes from enlarging a picture smaller than the window (for both the preview and the reading mode; also in Settings → Viewing)
- **Two pages**: D switches. The reading direction, in the display mode menu, is right to left (Japanese manga) or left to right. C switches Cover on Its Own, W Wide Pages on Their Own (spreads shown by themselves); how wide counts as wide is set beside Show wide pages alone in Settings → Preview Mode (width ÷ height greater than 1.00 by default). Shift+D and Ctrl+Shift+D put a blank page before or after the current pair, to set pairs that are one page off right. With the cover alone, a blank page comes before the cover, so that the cover is on the side the reading goes towards (on the left from right to left) and a click on it turns on; Shift+D on the cover takes that blank page away and puts it back. Blank pages are white on a dark background and black on a light one, and so in the thumbnails of Go to Page (Ctrl+G) by the theme
- **Rotating and flipping**: R rotates to the right, Shift+R to the left; H flips horizontally, V vertically (press again to flip back); this page only. Also in View → Rotate and Flip and the context menu
- **Auto-rotate** (the display mode menu, or Settings → Preview Mode): when the window is taller than wide, a page wider than tall is turned 90° to the right or left (as you choose), as on a screen turned upright; with two pages, only a page shown alone
- **Full screen**: F11, Alt+Enter or the middle button; Esc leaves it. The bars stay as the layout has them (see [The bars](#the-bars)); Tab shows or hides those that hide automatically
- **Immersive mode**: Shift+F11 (View → Immersive Mode): full screen with every bar of the preview and the reading mode hidden, whatever the layout; they show at the edges of the window or with Tab. The thumbnail mode shows its bars as always, so there it is full screen, and switching modes keeps it. Shift+F11, Esc or F11 leaves it, back to the window as it was
- **Scaling quality**: View → Scaling Quality: Auto (Recommended), No Smoothing: Pixels Kept (Nearest Neighbor), Fast (Bilinear), High Quality (Bicubic), Highest Quality (Lanczos); I goes through them. Auto is smooth when shrinking (area averaging) and high quality when enlarging (bicubic)
- **Animation**: P plays or pauses, `.` and `,` the next and previous frame, `]` and `[` faster and slower, `\` back to normal speed

### Reading mode

All the pages, one below the other, for webtoons.

- The wheel, ↓ and ↑ scroll; Space and Shift+Space (or PageDown and PageUp) scroll a screen; → and ← always go to the next and previous page (Page turn direction is a setting of the preview mode); Home and End to the start and end; you can also drag
- **Page width**: Ctrl+=, Ctrl+- or Ctrl+wheel changes it, Ctrl+0 goes back to 100%; M switches between a percentage of the window's width and the original size; click the width in the status bar to type it. Shrink Only, Never Enlarge in the page width menus (the toolbar, View → Page Width, the context menu) shows pages narrower than the column at their original size
- **The next volume**: the block below the last page says what comes next. Click it, or drag the pages up: an icon slides in over them from the bottom, its colour moving from this volume to the next one as you drag (this volume › the next one; to go back to the first page, an arrow up in a circle that fills). Let go once the next one has filled to go on to the next folder (as set in Settings → Viewing → After the last page); let go before that and the icon slides back out. Scrolling stops at the end; holding ↓ (or Space, PageDown, →) there works the same way: held for a moment (about 0.2 seconds), the icon slides in as you hold it and fills in about half a second more, and letting go then goes on (held all the way down to the end, it carries straight on); pressing it once tells you so. Above the first page is a block like it, out of view when a volume opens: scroll up to it, then click it, drag the pages down or hold ↑ (or ←) to go to the previous folder (when going on to the next folder is set), at its first page or at the bottom of its last page as set in Settings → Viewing → Back from the first page. Alt+↓ and Alt+↑ go there at once

## The bars

In the preview and the reading mode, the bars above (the menu bar, the toolbar and the bookmarks bar) and below (the page slider and the status bar) can each always show or hide automatically: Settings → Viewing → Layout (checked, a bar always shows), or View → Layout (Always Show the Top Bar and so on). A hidden bar shows over the pages when the mouse stays at its edge, without moving them, and hides again when the mouse leaves. Full screen has them as set. The thumbnail mode shows its bars always.

The left bar (its icons, and the panel an icon opens) shows always in the thumbnail mode; in the preview and the reading mode it hides automatically by default (Settings → Viewing → Layout → Left bar, or View → Layout → Always Show the Left Bar), showing when the mouse stays at the left edge of the window. It is between the bars above and below; the page slider, as wide as the window, is below it. While the mouse is on a bar that shows, no other bar shows; the corners of the left edge show the bars above and below, not the left bar. While the left bar shows over the pages, the bars showing with it stay together: none hides while the mouse is on any of them, and they hide together once it has left them all.

In the preview and the reading mode, Tab (View → Show or Hide the Control Bars) shows the bars that hide automatically over the pages, the left bar too, and hides them again; bars that always show stay as they are.

## The folder tree

The folder icon of the left bar opens the folder tree (View → Folder Tree, in every mode; it has no key unless you set one in Settings → Keyboard Shortcuts). It lists the drives, folders and archives, in the order of the thumbnails, and follows where you are, expanding down to it; opened with folders still to read, it shows Loading… until it is down there. Hidden folders are not listed, but when where you are is inside one (AppData, say), it is listed, its icon faint, until you leave it. A drive that is slow or not there only keeps its own folders loading. A long name is shortened in the middle; rest the mouse on it to see it whole.

- Double-click a folder or an archive, or press Enter on it: in the thumbnail mode it opens as a folder among the thumbnails does; in the preview and the reading mode at its first page. A click only selects it, and the arrow keys move without opening; the arrows beside the folders, or → and ←, expand and collapse them, and ← on a folder not expanded goes to the one it is in. Type the first letters of a name to go to a folder whose name starts with them
- Above the tree: the name of where you are (rest the mouse on it to see its whole path) and the pin. Click the name to bring the tree back to where you are (after scrolling away or collapsing all, say)
- **Finding a folder**: with the keys in the tree, Ctrl+F shows a find bar under the name: as you type, the next folder listed whose name holds the text is selected (not opened; only the folders of the levels expanded are looked at). Enter or F3 goes to the next one, Shift+Enter or Shift+F3 to the one before, from the top again after the last (a hint says so); the field turns red when none matches. ↑ and ↓ go through the texts found before (the tree has a history of its own; Settings → Thumbnail Mode clears it with the thumbnails' searches). The field shows how many folders match and which one is selected (2/8; while the panel is narrow the bar takes two rows, the count under the field), and the parts of their names that match are highlighted. Esc closes it, the keys back in the tree: Enter then opens the folder found
- The tree scrolls sideways to show the name of the folder selected when it goes on past the right, and, when it goes to where you are, the folders inside it
- Not pinned, the panel shows over the pages or the thumbnails, and closes when you click outside it or press Esc. Pinned, it stays open; when the left bar always shows (in the thumbnail mode, say), it takes its room beside the pages or thumbnails. Drag its right edge to make it wider or narrower
- Right-click an item: open, show in Explorer | new folder, bookmark | rename, delete | refresh, reveal where you are, collapse all (only the last two on the empty space). While the tree has the keys, F2 renames and Delete deletes the item selected in it. Where you are and the folders holding it cannot be renamed or deleted (F2 and Delete there tell you so), and Ctrl+Z does not undo what would change them until you are elsewhere
- Drag thumbnails onto a folder or a drive of the tree to move them there; pin the panel first. A folder you stay over for a moment expands
- Drag a folder or an archive of the tree onto another folder, of the tree or among the thumbnails, to move it there, or onto the bookmarks bar to bookmark it. Drives, where you are and the folders holding it are only bookmarked
- What you change in Tsuzuku shows in the tree at once; for changes made elsewhere, press F5

## Bookmarks and reading history

- **Reading history**: the History menu lists the last 10 volumes you read and the page you reached; click one to go back to that page, in the mode it was read in. The Reading History Manager (Ctrl+H, also in the History menu) lists every volume kept under the day it was read, each with the time, its folder and page; the field above it searches their names and folders. Open one (double-click or Enter), delete those selected (Delete) or clear them all; those no longer there are drawn faint. How many are kept is in Settings → General (10 to 1,000; 200 at first). The page shown as you open a volume is not where you read to until you turn a page or stay on it for a tenth of a second. The last volume you read, opened from the thumbnails, goes on at the page you reached (see [Thumbnail mode](#thumbnail-mode)); another volume read halfway, opened in another way (the thumbnails, File Explorer, the path bar, the previous or next volume and so on), starts at its first page, which becomes its page a tenth of a second later: to go back to the page you reached, open it from the History menu, the welcome screen or the Reading History Manager. Read to its last page, Finished takes the page's place, and it opens again from its first page
- **Bookmarks**: Ctrl+D or the star at the end of the location field bookmarks the folder, archive or page you are at. The bookmarks are on the bookmarks bar (Ctrl+Shift+B shows it), in the Bookmarks menu and in the Bookmark Manager, in folders you arrange by dragging; they can be exported and imported (10,000 at most at a time)

## Keyboard shortcuts

The usual ones; all can be changed in Settings → Keyboard Shortcuts, up to three keys for each action. In a key box, Esc goes back to the list and Tab moves on: these two cannot be set there (Reset brings back a default Tab). The list there has the actions changed most; Show All lists every one. The keys of the groups Global, File Operations and Bookmarks work in every mode, those of Animation in the preview and the reading mode: zooming in and out and going to the folders beside are set once for the three modes. The tooltips of the toolbar's buttons show their keys.

| Keys | What they do |
|------|--------------|
| 1, 2, 3 | Thumbnail, preview, reading mode |
| → ← | Next, previous page (preview mode: as Page turn direction is set; thumbnail mode: select the next, previous item) |
| PageDown, PageUp | Next, previous page (reading mode: a screen down, up) |
| Space, Shift+Space | A screen down, up |
| Home, End | First, last page |
| Alt+↓, Alt+↑ | Next, previous folder or archive |
| Ctrl+G | Go to a page |
| Backspace | Up a level |
| Alt+←, Alt+→ | Back, forward |
| F11, Alt+Enter | Full screen |
| Shift+F11 | Immersive mode |
| Esc | Leave immersive mode or full screen; or else back to the thumbnails |
| Tab | Show or hide the bars that hide automatically |
| Ctrl+L, Alt+D | Go to the location field |
| D | One page or two |
| M | Switch the display mode (reading mode: the page width) |
| Ctrl+=, Ctrl+-, Ctrl+0, Ctrl+1 | Zoom in, zoom out, fit to window, original size |
| R, Shift+R | Rotate right, left |
| H, V | Flip horizontally, vertically |
| I | Switch the scaling quality |
| P | Play, pause an animation |
| Ctrl+F | Search (thumbnail mode); ↑ ↓ in the search bar, the texts searched for before. In the folder tree, find a folder |
| Ctrl+Z; Ctrl+Y, Ctrl+Shift+Z | Undo; redo |
| Ctrl+D | Bookmark |
| Ctrl+O, Ctrl+Shift+O | Open a file, a folder |
| Ctrl+I, Ctrl+E | Image information, error list (press again to close) |
| Ctrl+H | Reading history manager |
| F1 | User Guide (the Help menu) |
| Ctrl+, | Settings |
| Alt+F4, Ctrl+Q | Exit |

## The mouse

In the preview and the reading mode, by default:

- **Click** (preview mode): by the reading direction. Right to left (the default), the left half of the page turns to the next page and the right half to the previous one; left to right, the other way around. With two pages side by side, the halves meet at the seam between them
- **Double-click**: full screen in the reading mode; in the preview mode too when a click does not turn pages (otherwise clicking twice turns two pages)
- **Middle button**: full screen
- **Right button**: the context menu, with the folders beside, the display mode or page width, the modes, bookmarking and the file operations, among others
- **Back button** (on the side): back, from the pages to the thumbnails. In the thumbnail mode the side buttons go back and forward
- **Wheel**: turns pages in the preview mode (Ctrl+wheel zooms), scrolls in the reading mode. In the preview mode a page larger than the window scrolls first. A touchpad only scrolls a page larger than the window, and turns no page (some touchpads send what a wheel does, and turn pages as a wheel). A page wider than the window scrolls sideways with the wheel tilted, a touchpad swiped sideways, or Shift+wheel

Settings → Mouse changes them for each mode: the double-click and the middle, right and side buttons can each do an action of the keyboard shortcuts, or nothing; a click can turn to the next page anywhere, or not turn pages; the wheel can zoom instead. With an action on the right button, Shift+right-click opens the context menu.

## Settings

File → Settings (Ctrl+,): the categories are at the left; click one, or press Alt and its letter, or Ctrl+Tab. Each page's Restore Defaults restores that page only; Restore All Defaults at the bottom left restores everything (it asks first). A change applies at once; Close or Esc closes the settings.

- **General**: language (Same as the System, the default when Tsuzuku starts the first time; English, Traditional Chinese, Simplified Chinese; after a restart), theme (dark, light, same as the system), font size, what opens at startup, the mode folders and pictures open in, how many volumes the reading history keeps
- **Thumbnail Mode**: the thumbnail size, the names and their font size, whether hidden files and folders are listed, how far down a search of the subfolders goes, clearing the search history
- **Viewing**: what the preview and the reading mode share: which bars hide (Layout: above, below, at the left), the scaling quality, the image size (shrink only, never enlarge), the background (the colour around the pages: the theme's, black, white, gray or your own), what turning past the last page does, where turning back past the first page opens the previous folder, the thumbnails while going to a page; the animations (autoplay, looping, when frames cannot be prepared in time, playback speed, in the double page)
- **Preview Mode**, **Reading Mode**: each mode's options, such as the display mode, the double page, the reading direction, the page turn direction, auto-rotate, the page width, the gap between pages
- **Files and Archives**: how to delete and whether to ask first; the external programs: several, each with a name (F2 or a double-click in the list changes it), the first is Open with External Program's, and File → Open With (and the thumbnails' context menu) lists them all, with the system's default program; with none, the system's default program opens it; the names in archives (their encoding)
- **Keyboard Shortcuts**: the keys of each action, up to three; Show All lists every action
- **Mouse**: what the mouse does in the preview and the reading mode (see [The mouse](#the-mouse))
- **Performance**: a performance preset (Save Memory, Standard, High Performance), or your own values under Details: the caches of thumbnails, pages and solid archives, the memory for images being prepared, the pages read ahead, and how many files are read, images prepared and animation frames prepared at once; the image size limit
- **Diagnostics**: the log files, crash dumps, the performance information for debugging (no key by default: the Keyboard Shortcuts page can give it one)

## Where the data is kept

Help → About Tsuzuku lists the actual places. Usually:

| | Windows | Linux |
|---|---------|-------|
| Settings (`settings.json`) | `%LOCALAPPDATA%\Tsuzuku` | `~/.config/Tsuzuku` |
| Bookmarks, reading history, search history | `%APPDATA%\Tsuzuku` | `~/.local/share/Tsuzuku` |
| Log files | `%LOCALAPPDATA%\Tsuzuku\logs` | `~/.local/share/Tsuzuku/logs` |

The portable version (Windows) keeps them all in the `data` folder beside `tsuzuku.exe`. After uninstalling, delete these folders if you do not need them any more.

When the settings, bookmarks or reading history cannot be saved (the disk full, a folder you cannot write to), the bottom right says so, and the log says why. Before its first save of each run, Tsuzuku copies the bookmarks and the reading history to `bookmarks.json.bak` and `history.json.bak` beside them. Bookmarks, reading history and search history saved by a later version of Tsuzuku are read, but this version does not save over them.

## Reporting a problem

Report it in the [Issues on GitHub](https://github.com/terry0174/tsuzuku/issues), with:

- What Help → About Tsuzuku copies with its Copy button (the version, the system and the libraries)
- The steps that lead to it
- The log: Help → Open Log Folder, the newest `tsuzuku-<date>-<time>.log`
- On Windows, after a crash, the `.dmp` file in the same folder; Tsuzuku tells you about it when it starts next

A picture that cannot be read says why on the page; the items of the current location that cannot be read (while they are still there) are listed in the Error List (Ctrl+E; press again to close), with those of the results when searching subfolders; double-click a row or press Enter to go to its item.

## Questions

- **HEIC pictures do not open**: HEIC and HEIF are not supported in this version
- **An archive with a password does not open**: not supported; its pages say so
- **Windows says "Windows protected your PC"**: see [Installing](#windows)
- **An antivirus blocks deleting or moving files**: Tsuzuku is not code-signed yet, and ransomware protection (of Windows Security, or of an antivirus) blocks the programs that are not signed from changing some folders: allow Tsuzuku there. Tsuzuku says so when Windows denies it access
- **The AppImage does not run**: check that it is executable, that the distribution's glibc is 2.35 or later (`ldd --version`), and that FUSE 3 is there (or run it with `--appimage-extract-and-run`)
- **Deleting, copying or moving says a name ends with a dot or a space** (Windows): Windows takes such a name (made in WSL or on another system) for the name without them, and would work on that other item: rename it first (F2), which works
- **On Linux, a folder looks empty or has items missing**: items whose names are not UTF-8 (the encoding of Linux desktops) cannot be shown, copied or deleted, and the bottom right says how many a folder has. A ZIP made on Japanese Windows and extracted with `unzip` gives such names, for example. Convert them with `convmv`: `convmv -f cp932 -t utf8 -r <folder>` lists what it would rename, and renames with `--notest` added (`cp932` is the Japanese Shift-JIS of Windows; `cp950` is Traditional Chinese, `cp936` Simplified Chinese). Until then, copying leaves them out, moving to another drive leaves the folder where it is, and deleting for good leaves them in their folder; each says why
