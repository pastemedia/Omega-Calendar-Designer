# Studio 3.0 release verification

Run CTest with the GUI enabled. The Studio 3 scenario covers business setup, nested groups, asset placement, edited curves, autosave reopening, version history, favourites and photo transfer between projects. For the optional Ghostscript path, run the Studio 3 test executable with a writable output folder and an absolute path to a CMYK printer profile. It generates a test proof using the installed gs executable.

The Windows workflow runs an additional scaled desktop test, performs a per-user silent installation on a disposable runner, launches the installed application in snapshot mode, checks the generated UI image, wall PDF and desk image, and uninstalls it. This does not exercise interactive wizard choices.

On release tags only, the workflow can sign the two applications and installer using repository secrets WINDOWS_PFX_BASE64 and WINDOWS_PFX_PASSWORD. Keep certificate material outside the repository. Unconfigured builds are unsigned. With a configured certificate the workflow requires a valid timestamped signature.

Before general distribution, test a clean install and upgrade from 2.4 on Windows 10 and 11, including an account without administrator rights. Check non-English paths, 100–200% scaling, two monitors with different scaling, printer output, recovery after forced termination and a real batch job with representative photos. Confirm publisher identity and signing on the downloaded package. Validate the final commercial PDF with a standards-aware preflight product and the target print provider.

For a first-use trial, give new users the logo, photo, dates and business details without operating instructions. Time their first usable PDF, note any help requested, then ask them to change the year, correct an event and restore a prior version. The five-minute goal is a target until measured with users.
