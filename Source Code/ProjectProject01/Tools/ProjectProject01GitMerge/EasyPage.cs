using System.Diagnostics;
using System.Text.RegularExpressions;

namespace ProjectDFSDGitManager;

// "쉬운 작업" tab (12-08, user request: too many buttons). Six big buttons in workflow order on top of the existing
// features; nothing is removed. The other tabs show only when "고급 기능 보기" is checked (remembered per PC).
// Every step goes through the same Execute/Confirm/Guard paths and the same PR guards as the advanced tabs.
internal sealed partial class ManagerForm
{
    private readonly Label easyState = new() { AutoSize = true, Margin = new Padding(0, 0, 0, 6) };
    private readonly Label easyNext = new() { AutoSize = true, Margin = new Padding(0, 0, 0, 10) };
    private readonly CheckedListBox easyFiles = new() { Dock = DockStyle.Fill, CheckOnClick = true, IntegralHeight = false, HorizontalScrollbar = true };
    private readonly TextBox easyMessage = new() { Dock = DockStyle.Fill, PlaceholderText = "무엇을 바꿨는지 한 줄 (이 프로젝트는 영어)" };
    private readonly Label easyFilesLabel = new() { Text = "③에서 저장할 파일 (체크한 파일만 커밋 · Saved/Binaries/Intermediate는 처음부터 빠짐)", AutoSize = true };
    private readonly CheckBox showAdvanced = new() { Text = "고급 기능 보기 (탭 10개 · 모든 기능)", AutoSize = true };
    private readonly List<TabPage> advancedPages = [];
    private TabPage? easyPage;
    private static readonly string[] NeverCommit = ["/Saved/", "/Binaries/", "/Intermediate/", "/DerivedDataCache/", ".vs/"];
    private static string SettingsFile => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "GitManager", "show-advanced.txt");
    internal bool AdvancedVisible { get => showAdvanced.Checked; set => showAdvanced.Checked = value; }

    private void BuildEasyPage()
    {
        advancedPages.AddRange(tabs.TabPages.Cast<TabPage>());
        easyPage = new TabPage("쉬운 작업") { AutoScroll = true, AutoScrollMinSize = new Size(S(760), S(430)) };
        var layout = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, Padding = new Padding(S(12)) };
        layout.ColumnStyles.Add(new(SizeType.Percent, 100));
        // Rows: state, next step, six buttons, small buttons, file-list label, file list (takes the spare height), message, advanced toggle.
        for (int i = 0; i < 8; i++) layout.RowStyles.Add(i == 5 ? new RowStyle(SizeType.Percent, 100) : new RowStyle(SizeType.AutoSize));
        easyState.Font = new Font(Font.FontFamily, Font.Size + 1.5f, FontStyle.Bold); easyNext.Font = new Font(Font.FontFamily, Font.Size + 0.5f);
        easyNext.ForeColor = Color.FromArgb(126, 162, 255);
        layout.Controls.Add(easyState); layout.Controls.Add(easyNext);

        var grid = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 3, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink };
        for (int i = 0; i < 3; i++) grid.ColumnStyles.Add(new(SizeType.Percent, 33.3f));
        grid.Controls.Add(Big("① 최신 받기", EasyUpdate)); grid.Controls.Add(Big("② 새 작업 시작", EasyNewWork)); grid.Controls.Add(Big("③ 저장하기 (커밋)", EasyCommit));
        grid.Controls.Add(Big("④ 올리기 (push)", EasyPush)); grid.Controls.Add(Big("⑤ PR 만들기", EasyPullRequest)); grid.Controls.Add(Big("⑥ 검사 · 승인 · 합치기", EasyMerge));
        layout.Controls.Add(grid);

        var small = Flow();
        small.Controls.Add(Button("상태 새로고침", () => RefreshRepository(Service.Repository)));
        small.Controls.Add(Button("팀원 PR 검토하기", EasyReview));
        small.Controls.Add(Button("사용 가이드 열기", EasyGuide));
        small.Controls.Add(Button("로그 보기", ToggleLog));
        layout.Controls.Add(small);
        easyFilesLabel.Margin = new Padding(0, S(8), 0, S(4)); layout.Controls.Add(easyFilesLabel);
        layout.Controls.Add(easyFiles);
        var messageRow = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 2, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink };
        messageRow.ColumnStyles.Add(new(SizeType.AutoSize)); messageRow.ColumnStyles.Add(new(SizeType.Percent, 100));
        messageRow.Controls.Add(new Label { Text = "커밋 메시지", AutoSize = true, Anchor = AnchorStyles.Left }); messageRow.Controls.Add(easyMessage);
        layout.Controls.Add(messageRow); layout.Controls.Add(showAdvanced);
        easyPage.Controls.Add(layout);
        tabs.TabPages.Insert(0, easyPage); tabs.SelectedIndex = 0;
        TidyAdvancedPages();

        try { showAdvanced.Checked = File.Exists(SettingsFile) && File.ReadAllText(SettingsFile).Trim() == "1"; } catch { showAdvanced.Checked = false; }
        ApplyAdvanced();
        showAdvanced.CheckedChanged += (_, _) =>
        {
            ApplyAdvanced();
            if (SuppressInitialRefresh) return; // self-tests must not change the user's saved choice
            try { Directory.CreateDirectory(Path.GetDirectoryName(SettingsFile)!); File.WriteAllText(SettingsFile, showAdvanced.Checked ? "1" : "0"); } catch { }
        };
    }

    private Button Big(string text, Func<Task> action)
    {
        var button = Button(text, action); button.Dock = DockStyle.Fill; button.MinimumSize = new Size(S(200), S(64));
        button.Font = new Font(Font.FontFamily, Font.Size + 2f, FontStyle.Bold); button.Margin = new Padding(S(6)); return button;
    }

    private void ApplyAdvanced()
    {
        tabs.SuspendLayout();
        foreach (var page in advancedPages) tabs.TabPages.Remove(page);
        // Pages removed before the form-wide theme pass miss it, so theme them when they come back.
        if (showAdvanced.Checked) foreach (var page in advancedPages) { tabs.TabPages.Add(page); ApplyTheme(page); }
        ApplyButtonColors();
        tabs.ResumeLayout(); if (easyPage != null && !showAdvanced.Checked) tabs.SelectedTab = easyPage;
        ApplyChrome();
    }

    private static bool IsMain(string branch) => branch is "main" or "master";
    private static bool Excluded(string path) => NeverCommit.Any(x => ("/" + path.Replace('\\', '/')).Contains(x, StringComparison.OrdinalIgnoreCase));

    // Called at the end of RefreshRepository: local git only (no network) so it stays fast.
    private async Task UpdateEasyStatus()
    {
        if (git == null) return;
        var branch = await Service.CurrentBranch(); var changed = await Service.Changes();
        // New files start checked (build output folders unchecked); a file the user unchecked stays unchecked across refreshes.
        var unchecked_ = Enumerable.Range(0, easyFiles.Items.Count).Where(i => !easyFiles.GetItemChecked(i)).Select(i => (string)easyFiles.Items[i]).ToHashSet();
        easyFiles.Items.Clear();
        foreach (var item in changed) easyFiles.Items.Add(item.Path, !Excluded(item.Path) && !unchecked_.Contains(item.Path));
        easyFiles.Visible = easyFilesLabel.Visible = changed.Count > 0;
        var upstream = await Service.Git(new[] { "rev-parse", "--abbrev-ref", "@{upstream}" }, false);
        var ahead = upstream.Code == 0 ? (await Service.Git("rev-list", "--count", "@{upstream}..HEAD")).Output.Trim() : "";
        var mainAhead = (await Service.Git(new[] { "rev-list", "--count", "HEAD..origin/main" }, false)).Output.Trim();
        var mine = (await Service.Git(new[] { "cherry", "origin/main", "HEAD" }, false)).Output.Split('\n', StringSplitOptions.RemoveEmptyEntries).Count(x => x.StartsWith('+'));
        var operation = await PendingOperation();
        easyState.Text = $"지금 브랜치: {branch}   ·   바뀐 파일 {changed.Count}개" + (upstream.Code == 0 ? $"   ·   안 올린 커밋 {ahead}개" : mine > 0 ? $"   ·   아직 원격에 없음 (커밋 {mine}개)" : "")
            + (mainAhead is { Length: > 0 } and not "0" ? $"   ·   main이 {mainAhead}개 앞섬" : "");
        easyNext.Text = "다음 할 일 ▶ " + (operation.Length > 0 ? $"{operation} 진행 중입니다. 고급 기능 → 브랜치 탭에서 충돌을 풀고 '계속' 또는 '중단'"
            : IsMain(branch) ? (changed.Count > 0 ? "main에서 파일이 바뀌었습니다. ② 새 작업 시작으로 작업 브랜치를 만드세요 (바뀐 파일은 같이 옮겨 갑니다)" : "① 최신 받기 → ② 새 작업 시작")
            : changed.Count > 0 ? "③ 저장하기 — 메시지를 쓰고 저장할 파일을 체크하세요"
            : upstream.Code != 0 && mine > 0 ? "④ 올리기"
            : upstream.Code == 0 && ahead != "0" ? "④ 올리기"
            : mine > 0 ? "⑤ PR 만들기 (이미 만들었다면 ⑥ 검사 · 승인 · 합치기)"
            : "이 브랜치의 작업은 main에 들어가 있습니다. ① 최신 받기 → ② 새 작업 시작 (새 이름)");
    }

    private async Task EasyUpdate()
    {
        var branch = await Service.CurrentBranch();
        await Execute("원격의 최신 정보를 받아옵니다. 작업 파일은 바꾸지 않습니다.", ["fetch", "--prune", "origin"], confirmation: false);
        if (IsMain(branch)) { await Execute("main을 원격 main으로 빨리 감기만 합니다(병합 커밋을 만들지 않음). 갈라져 있으면 멈춥니다.", ["pull", "--ff-only", "origin", branch], confirmation: false); status.Text = "main을 최신으로 받았습니다."; return; }
        var behind = (await Service.Git("rev-list", "--count", "HEAD..origin/main")).Output.Trim();
        status.Text = behind == "0" ? "최신입니다." : $"원격 정보를 받았습니다. main이 {behind}개 앞서 있습니다 — 지금 작업은 그대로 두고, 합칠 때 GitHub이 최신 main 위로 얹어 줍니다.";
        ShowMessage("최신 받기", status.Text, false, false);
    }

    private async Task EasyNewWork()
    {
        await Service.Git("fetch", "--prune", "origin");
        var current = await Service.CurrentBranch();
        var answer = Ask("새 작업 시작", ("새 브랜치 이름 — Develop/<영역><순번> 또는 Document/<영역><순번> (합친 브랜치 이름은 다시 쓰지 않음)", await SuggestBranch(current)));
        if (answer == null) return; var name = ValidBranch(answer[0]);
        if (!Regex.IsMatch(name, @"^(Develop|Document)/[A-Za-z][A-Za-z0-9]*$") && !Confirm($"'{name}'은 정한 형식(Develop/<영역><순번>, Document/<영역><순번>)이 아닙니다. 그대로 만들까요?")) return;
        var exists = (await Service.Git(new[] { "rev-parse", "--verify", "--quiet", "refs/remotes/origin/" + name }, false)).Code == 0
            || (await Service.Git(new[] { "rev-parse", "--verify", "--quiet", "refs/heads/" + name }, false)).Code == 0;
        if (exists) throw new InvalidOperationException($"'{name}'은 이미 있는 브랜치입니다. 순번을 올린 새 이름을 쓰세요 (예: {await SuggestBranch(name)}).");
        var dirty = (await Service.Changes()).Count;
        await Execute($"최신 main(origin/main)에서 새 작업 브랜치 '{name}'를 만들고 그 브랜치로 바꿉니다." + (dirty > 0 ? $"\n바뀐 파일 {dirty}개는 새 브랜치로 같이 옮겨 갑니다(충돌하면 Git이 멈추고 아무것도 바꾸지 않습니다)." : ""), ["switch", "-c", name, "origin/main"]);
    }

    private async Task<string> SuggestBranch(string current)
    {
        var match = Regex.Match(current, @"^(?<base>(Develop|Document)/[A-Za-z][A-Za-z]*?)(?<n>\d*)$");
        if (!match.Success) return "Develop/";
        var stem = match.Groups["base"].Value; var n = int.TryParse(match.Groups["n"].Value, out var v) ? v : 1;
        var refs = (await Service.Git("for-each-ref", "--format=%(refname:lstrip=-2)", "refs/heads", "refs/remotes/origin")).Output;
        var used = refs.Split('\n', StringSplitOptions.RemoveEmptyEntries).Select(x => x.Trim()).ToHashSet(StringComparer.OrdinalIgnoreCase);
        // lstrip=-2 keeps "Develop/X" for local and remote refs alike.
        do n++; while (used.Contains(stem + n)); return stem + n;
    }

    private async Task EasyCommit()
    {
        var branch = await Service.CurrentBranch();
        if (IsMain(branch)) throw new InvalidOperationException("main에는 바로 저장하지 않습니다. ② 새 작업 시작으로 작업 브랜치를 먼저 만드세요. 바뀐 파일은 같이 옮겨 갑니다.");
        if (string.IsNullOrWhiteSpace(easyMessage.Text)) throw new InvalidOperationException("커밋 메시지를 쓰세요 (무엇을 바꿨는지 한 줄, 이 프로젝트는 영어).");
        var files = easyFiles.CheckedItems.Cast<string>().ToList();
        if (files.Count == 0) throw new InvalidOperationException("저장할 파일을 체크하세요.");
        var blocked = files.Where(Excluded).ToList();
        if (blocked.Count > 0 && !Confirm("빌드 결과물 폴더(Saved/Binaries/Intermediate/DerivedDataCache)의 파일이 체크되어 있습니다. 보통 커밋하지 않습니다. 그래도 넣을까요?\n\n" + string.Join("\n", blocked.Take(10)), true)) return;
        if (!Confirm($"브랜치 '{branch}'에 파일 {files.Count}개를 저장(커밋)합니다.\n메시지: {easyMessage.Text}\n\n" + string.Join("\n", files.Take(15)) + (files.Count > 15 ? $"\n… 외 {files.Count - 15}개" : ""))) return;
        await Execute("체크한 파일을 스테이지에 올립니다.", ["add", "--all", "--", .. files], confirmation: false);
        await Execute("스테이지에 올린 파일을 커밋합니다.", ["commit", "-m", easyMessage.Text.Trim()], confirmation: false);
        easyMessage.Clear(); status.Text = "저장했습니다. 다음은 ④ 올리기.";
    }

    private async Task EasyPush()
    {
        var branch = await Service.CurrentBranch();
        if (IsMain(branch) || branch == "분리된 HEAD") throw new InvalidOperationException("main은 PR로만 바뀝니다. 작업 브랜치에서 올리세요.");
        await Execute($"'{branch}'의 커밋을 원격 '{branch}'로 올립니다(강제 푸시 아님).", ["push", "--set-upstream", "origin", "HEAD:refs/heads/" + branch]);
        // The pull request and auto-merge come with the push (user, 2026-12-10, issue #36). The PR is opened in the pusher's
        // name, so the checks run and the approval rule holds (a bot-opened PR would run no checks and let its author approve);
        // auto-merge then merges it with "Rebase and merge" once a teammate approved and the required checks passed.
        await RefreshPullRequests();
        if (OpenPullRequestFor(branch) is { } open)
        {
            await EnableAutoMerge(open.Number);
            status.Text = $"올렸습니다. PR #{open.Number}에 바로 반영됩니다(승인 + 검사가 끝나면 자동으로 합쳐짐).";
            return;
        }
        if (await BranchWasMerged(branch))
        {
            ShowMessage("올리기", $"'{branch}'는 이미 PR로 합쳐진 브랜치라 새 PR을 열지 않았습니다(합친 브랜치는 다시 쓰지 않음).\n② 새 작업 시작으로 새 이름의 브랜치를 만들어 커밋을 옮기세요.", false, false);
            return;
        }
        var number = await OpenPullRequest(branch);
        await EnableAutoMerge(number);
        status.Text = $"올리고 PR #{number}을 열었습니다. 팀원 승인 + 검사가 끝나면 자동으로 합쳐집니다(⑥에서 진행 확인).";
    }

    private async Task EasyPullRequest()
    {
        var branch = await Service.CurrentBranch(); await RefreshPullRequests();
        var open = OpenPullRequestFor(branch);
        if (open != null) { ShowMessage("PR 만들기", $"이 브랜치의 PR #{open.Number}이 이미 열려 있습니다. 새 커밋은 push하면 그 PR에 바로 반영됩니다.\n⑥ 검사 · 승인 · 합치기로 진행하세요.", false, false); return; }
        await CreatePullRequest();
    }

    private PullRequestInfo? OpenPullRequestFor(string branch) =>
        pullRequests.Rows.Cast<DataGridViewRow>().Select(r => r.Tag).OfType<PullRequestInfo>().FirstOrDefault(x => x.Head == branch);

    private async Task EasyMerge()
    {
        var branch = await Service.CurrentBranch(); await RefreshPullRequests();
        var pr = OpenPullRequestFor(branch);
        if (pr == null) { ShowMessage("검사 · 승인 · 합치기", $"'{branch}'의 열린 PR이 없습니다. 이미 합쳐졌다면 ① 최신 받기 → ② 새 작업 시작, 아직이면 ⑤ PR 만들기.", false, false); return; }
        var mine = pr.Author == ghLogin;
        var lines = new List<string> { $"PR #{pr.Number} {pr.Title}", $"자동 검사: {pr.ChecksText}", $"검토: {pr.ReviewText}", $"병합 상태: {pr.MergeText}", "" };
        string? blocker = pr.Draft ? "초안 PR입니다. 웹에서 'Ready for review'로 바꾸세요."
            : pr.Failed > 0 ? "검사가 실패했습니다. 고쳐서 ③ 저장 → ④ 올리기 하면 같은 PR에서 다시 검사합니다."
            : !pr.AllPassed ? "검사가 아직 진행 중입니다. 끝나면 다시 누르세요 (언리얼 빌드는 빌드 서버가 비면 시작합니다)."
            : pr.MergeState == "DIRTY" ? "main과 충돌합니다. 가이드 6장(충돌)대로 rebase로 풀고 새 이름 브랜치로 새 PR을 여세요."
            : pr.MergeState == "BEHIND" ? "main보다 뒤처져 있습니다. 웹 PR 화면에서 'Update branch' 옆 ▼ → 'Update with rebase'를 누르고 검사가 다시 끝나면 합치세요."
            : pr.Review == "CHANGES_REQUESTED" ? "수정 요청을 받았습니다. 고쳐서 ③ 저장 → ④ 올리기 하고 다시 승인을 받으세요."
            : pr.Review != "APPROVED" ? (mine ? "팀원 1명의 승인을 기다리는 중입니다. 팀원에게 PR 번호를 알려 승인을 부탁하세요 (자기 PR은 스스로 승인할 수 없음)." : "승인이 필요합니다.")
            : null;
        if (blocker != null)
        {
            lines.Add("▶ " + blocker);
            if (ShowMessage("검사 · 승인 · 합치기", string.Join("\n", lines) + "\n\nPR을 웹에서 열까요?", true, false)) OpenUrl(pr.Url);
            return;
        }
        foreach (DataGridViewRow row in pullRequests.Rows) if (row.Tag is PullRequestInfo x && x.Number == pr.Number) { pullRequests.CurrentCell = row.Cells[0]; break; }
        await MergePullRequest();
        status.Text += " 다음은 ① 최신 받기 → ② 새 작업 시작 (새 이름).";
    }

    private async Task EasyReview()
    {
        await RefreshPullRequests();
        var others = pullRequests.Rows.Cast<DataGridViewRow>().Select(r => r.Tag).OfType<PullRequestInfo>().Where(x => x.Author != ghLogin).ToList();
        if (others.Count == 0) { ShowMessage("팀원 PR 검토", "검토할 팀원 PR이 없습니다.", false, false); return; }
        var text = string.Join("\n", others.Select(x => $"#{x.Number} {x.Author}: {x.Title}  ·  검사 {x.ChecksText}  ·  {x.ReviewText}"));
        if (!ShowMessage("팀원 PR 검토", text + "\n\n고급 기능의 'PR · 자동 검사' 탭으로 갑니다. PR을 고르고 '변경 파일 보기' → '검토 승인'을 누르세요.", true, false)) return;
        showAdvanced.Checked = true; tabs.SelectedTab = advancedPages.First(p => p.Text.StartsWith("PR"));
    }

    private Task EasyGuide()
    {
        var path = Path.Combine(Service.Repository, "Source Code", "ProjectProject01", "Docs", "GitWorkflowGuide.html");
        if (!File.Exists(path)) path = Directory.EnumerateFiles(Service.Repository, "GitWorkflowGuide.html", SearchOption.AllDirectories).FirstOrDefault() ?? throw new InvalidOperationException("가이드 파일(GitWorkflowGuide.html)을 찾지 못했습니다. ① 최신 받기 후 다시 시도하세요.");
        Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); return Task.CompletedTask;
    }
}
