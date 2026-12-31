# Security

## Supported versions

Only the [latest release](https://github.com/pegahertz/raf/releases/latest) gets fixes. **Versions before 2.7.1 load a VST3 from any path written in a patch or project.** Update before you open patches from other people.

## Reporting a problem

Open an [issue](https://github.com/pegahertz/raf/issues/new) titled "Security" that says only which part of Raf is affected. Leave out the details and any proof-of-concept file; you will get a private place to send them. If the repository's **Security** tab shows **Report a vulnerability**, use that instead.

Useful in a report: the Raf version, your Windows and FL Studio versions, and the shortest steps that show the problem.

## Which plugins Raf loads

A `.rafpatch` file or an FL project names the VST3 effects it uses by path. Loading a VST3 runs its code, so since 2.7.1 Raf checks the path first:

- The file has to be a `.vst3` in one of the standard folders, `C:\Program Files\Common Files\VST3` or `%LOCALAPPDATA%\Programs\Common\VST3`.
- Network paths, relative paths and paths with `..` are refused from their text alone. Windows is not asked about them, so no connection is opened.
- Links are read, not followed. A link in the Program Files folder may lead to another drive of the same computer, because only an administrator can create it. Any other link has to end in a standard folder.
- If a path is refused, Raf looks for an installed plugin with the same file name. If there is none, the card shows an error and nothing is loaded.

The code is in [`Source/TrustedPath.cpp`](Source/TrustedPath.cpp), its test is section `trust` in [`Tests/Round5Tests.cpp`](Tests/Round5Tests.cpp).

## What this does not cover

- Raf trusts every plugin in the standard folders. A hosted VST3 runs inside FL Studio with your rights, as it does without Raf.
- A patch or project also carries the saved settings of a hosted plugin, and Raf passes them on. How safely a plugin reads them is up to that plugin.
- A patch with Granulator can name a sound file by path, and that path may lead to another computer. The file is read as sound, never run, but Windows may try to sign in to that computer.
- The installer is not code-signed. Compare its SHA-256 with `SHA256SUMS.txt` on the release page.
