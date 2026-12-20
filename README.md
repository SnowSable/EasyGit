# EasyGIT

EasyGIT is a Windows desktop app for publishing a local folder to GitHub. Paste a repository URL, drop in a folder, and review the files before you push. You can start with an ordinary folder and an empty GitHub repository.

## Getting started

You'll need 64-bit Windows, [Git for Windows](https://gitforwindows.org/), and an existing GitHub.com repository you can write to. If you downloaded the source, [build the app](#build-from-source) first.

1. Open `EasyGIT.exe` and paste a repository URL such as `https://github.com/owner/repo`. The shorter `owner/repo` form also works.
2. Paste a [GitHub personal access token](https://docs.github.com/en/authentication/keeping-your-account-and-data-secure/managing-your-personal-access-tokens#creating-a-fine-grained-personal-access-token) and click **Save token**. For a fine-grained token, select the target repository and grant **Contents → Read and write**.
3. Drag a folder into the window or click **Browse**.
4. Choose an upload mode and enter a commit message.
5. Click **Review changes**. Check the destination, branch, and list of added and updated files.
6. Click **Push to GitHub**. EasyGIT checks the remote branch and shows the short commit ID when the push is verified.

> [!TIP]
> **The folder’s contents go to the repository root.** If you select `MyGame`, the file `MyGame/src/main.lua` appears as `src/main.lua` on GitHub.

## Choosing a branch

| Mode | When to use it | What happens |
| --- | --- | --- |
| **Merge** | You want to update an existing branch. | EasyGIT adds a commit to the selected branch. Leave the branch blank to use the default, or `main` for an empty repository. |
| **New branch** | You want to review your upload separately. | Enter an unused name such as `feature/new-map`. EasyGIT starts from the default branch and pushes the changes to the new branch. |

**Merge** replaces files at matching paths and keeps remote-only files. It does not combine conflicting edits line by line. **New branch** leaves the original branch unchanged. You can open a pull request separately.

## What gets uploaded

- EasyGIT reads the selected folder using a temporary Git workspace. Your local Git index and commit history stay untouched.
- The review screen lists added files with `+` and updated files with `~`. If you edit a file after review, click **Back** and review again to include the edit.
- EasyGIT respects local `.gitignore` rules and skips common generated folders such as `node_modules`, `.vs`, and `__pycache__`.
- Files larger than 100 MiB stop the upload. Exclude them in `.gitignore` or manage them separately with Git LFS.
- Commits use `EasyGIT <easygit@localhost>` as the author. Your token authenticates the push.

> [!IMPORTANT]
> Check the file list for secrets before pushing. EasyGIT skips common private files such as `.env`, `*.pem`, and `*.key`, but it does not scan file contents. An `.env.example` file can be uploaded.

## Managing your token

EasyGIT saves one token for the current Windows user in **Windows Credential Manager** under `EasyGIT:github.com`. Paste a new token and click **Replace** to switch credentials. **Forget** removes the local copy. To revoke a token, use [GitHub token settings](https://github.com/settings/tokens).

## Troubleshooting

| Message | What to do |
| --- | --- |
| GitHub denied access | Check the repository URL, token expiration, and write access to the selected repository. |
| The remote branch changed during review | Review again to include the latest remote changes before pushing. |
| GitHub branch rules rejected the push | Try **New branch** and follow the repository’s pull request process. |
| The selected files already match the repository | No commit is needed. Check the folder and branch if you expected changes. |

## Build from source

Install Visual Studio with **Desktop development with C++** and a Windows SDK. The [C++ project](EasyGIT.vcxproj) targets x64 and uses the v143 toolset with Visual Studio 2022 or v145 with Visual Studio 2026.

Open [EasyGIT.sln](EasyGIT.sln), select **Release | x64**, and choose **Build → Build Solution**. Alternatively, run the following from a Visual Studio Developer PowerShell in the repository root.

```powershell
msbuild .\EasyGIT.sln /p:Configuration=Release /p:Platform=x64
.\x64\Release\EasyGIT.exe
```

