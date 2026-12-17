using System.Diagnostics;
using System.Text.Json;

namespace ProjectDFSDGitManager;

// "PR · 자동 검사" tab (2026-12-08): see open pull requests with their checks and review state, run or re-run the
// checks, approve a teammate's PR or a waiting outside-contributor run, and merge with "Rebase and merge" only after
// every check passed. Uses the GitHub CLI (gh) logged in on this PC. Rules: section 3-7 of the dev-rule draft
// (PR merge without merge commits, rebase onto the latest main right before merging, no revert).
internal sealed record PullRequestInfo(int Number, string Title, string Author, string Head, string Base, string Url,
    string Review, string MergeState, bool Draft, int Passed, int Failed, int Pending, string HeadSha)
{
    public string ChecksText => Failed > 0 ? $"실패 {Failed} · 통과 {Passed}" : Pending > 0 ? $"진행 {Pending} · 통과 {Passed}" : Passed > 0 ? $"모두 통과 ({Passed})" : "검사 없음";
    public bool AllPassed => Passed > 0 && Failed == 0 && Pending == 0;
    public string ReviewText => Review switch { "APPROVED" => "승인됨", "CHANGES_REQUESTED" => "수정 요청", "REVIEW_REQUIRED" => "검토 필요", _ => "검토 없음" };
    public string MergeText => MergeState switch
    {
        "CLEAN" => "병합 가능", "BEHIND" => "main보다 뒤처짐 · rebase 필요", "DIRTY" => "충돌 · rebase로 해결", "BLOCKED" => "막힘(검사·승인)",
        "UNSTABLE" => "검사 미통과", "DRAFT" => "초안", "UNKNOWN" => "계산 중", _ => MergeState
    };

    // gh pr list --json number,title,author,headRefName,baseRefName,url,reviewDecision,mergeStateStatus,isDraft,statusCheckRollup,headRefOid
    internal static List<PullRequestInfo> Parse(string json)
    {
        var list = new List<PullRequestInfo>();
        using var document = JsonDocument.Parse(string.IsNullOrWhiteSpace(json) ? "[]" : json);
        foreach (var pr in document.RootElement.EnumerateArray())
        {
            int passed = 0, failed = 0, pending = 0;
            if (pr.TryGetProperty("statusCheckRollup", out var checks) && checks.ValueKind == JsonValueKind.Array)
                foreach (var check in checks.EnumerateArray())
                {
                    // CheckRun: status + conclusion; StatusContext: state.
                    string status = Text(check, "status"), conclusion = Text(check, "conclusion"), state = Text(check, "state");
                    string result = conclusion.Length > 0 ? conclusion : state;
                    if (status is "QUEUED" or "IN_PROGRESS" or "PENDING" or "WAITING" or "REQUESTED" || result is "PENDING" or "EXPECTED") pending++;
                    else if (result is "SUCCESS" or "NEUTRAL" or "SKIPPED") passed++;
                    else if (result.Length > 0) failed++; // FAILURE, CANCELLED, TIMED_OUT, ACTION_REQUIRED, ERROR, STALE, STARTUP_FAILURE
                    else pending++;
                }
            list.Add(new PullRequestInfo(pr.GetProperty("number").GetInt32(), Text(pr, "title"),
                pr.TryGetProperty("author", out var author) ? Text(author, "login") : "", Text(pr, "headRefName"), Text(pr, "baseRefName"),
                Text(pr, "url"), Text(pr, "reviewDecision"), Text(pr, "mergeStateStatus"), pr.TryGetProperty("isDraft", out var draft) && draft.GetBoolean(),
                passed, failed, pending, Text(pr, "headRefOid")));
        }
        return list;
    }
    private static string Text(JsonElement element, string name) =>
        element.TryGetProperty(name, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() ?? "" : "";
}

internal sealed partial class ManagerForm
{
    private readonly DataGridView pullRequests = Grid();
    private readonly TextBox pullRequestDetails = new() { Multiline = true, Dock = DockStyle.Fill, ReadOnly = true, ScrollBars = ScrollBars.Both, WordWrap = false };
    private readonly Label pullRequestStatus = new() { Dock = DockStyle.Fill, AutoEllipsis = true, MinimumSize = new Size(0, S(38)), Text = "새로고침을 누르면 GitHub 상태를 읽습니다." };
    private const string RunnerTask = "GitHub Actions Runner (ProjectDSFD unreal)", BuildWorkflow = "unreal-build.yml";
    private string? ghLogin;

    private void BuildPullRequestPage()
    {
        var page = Page("PR · 자동 검사"); var layout = PageLayout(4);
        layout.RowStyles.Add(new(SizeType.AutoSize)); layout.RowStyles.Add(new(SizeType.AutoSize));
        layout.RowStyles.Add(new(SizeType.Percent, 55)); layout.RowStyles.Add(new(SizeType.Percent, 45));
        var actions = Flow();
        actions.Controls.Add(Button("PR 새로고침", RefreshPullRequests));
        actions.Controls.Add(Button("PR 만들기", CreatePullRequest));
        actions.Controls.Add(Button("충돌 미리 진단", DiagnoseConflicts));
        actions.Controls.Add(Button("PR 웹으로 열기", () => { OpenUrl(SelectedPullRequest().Url); return Task.CompletedTask; }));
        actions.Controls.Add(Button("변경 파일 보기", ShowPullRequestFiles));
        actions.Controls.Add(Button("검사 다시 실행", RerunPullRequestChecks));
        actions.Controls.Add(Button("언리얼 빌드 수동 실행", RunUnrealBuild));
        actions.Controls.Add(Button("검토 승인", ApprovePullRequest));
        actions.Controls.Add(Button("외부 기여자 실행 승인", ApproveWaitingRuns));
        actions.Controls.Add(Button("병합 (Rebase and merge)", MergePullRequest));
        actions.Controls.Add(Button("빌드 서버 상태", ShowRunnerStatus));
        actions.Controls.Add(Button("빌드 서버 켜기", StartRunner));
        actions.Controls.Add(Button("팀원 빌드 서버 등록 토큰", CreateRunnerToken));
        layout.Controls.Add(actions, 0, 0); layout.Controls.Add(pullRequestStatus, 0, 1);
        pullRequests.Columns.Add("Number", "#"); pullRequests.Columns[0].FillWeight = 6;
        pullRequests.Columns.Add("Title", "제목"); pullRequests.Columns[1].FillWeight = 26;
        pullRequests.Columns.Add("Author", "작성자"); pullRequests.Columns[2].FillWeight = 10;
        pullRequests.Columns.Add("Branch", "브랜치 → 대상"); pullRequests.Columns[3].FillWeight = 20;
        pullRequests.Columns.Add("Checks", "자동 검사"); pullRequests.Columns[4].FillWeight = 14;
        pullRequests.Columns.Add("Review", "검토"); pullRequests.Columns[5].FillWeight = 9;
        pullRequests.Columns.Add("Merge", "병합 상태"); pullRequests.Columns[6].FillWeight = 15;
        pullRequests.SelectionChanged += async (_, _) => { if (!busy && !loading && pullRequests.CurrentRow?.Tag is PullRequestInfo pr) await Guard(() => ReadPullRequest(pr)); };
        layout.Controls.Add(pullRequests, 0, 2); layout.Controls.Add(pullRequestDetails, 0, 3); page.Controls.Add(layout);
    }

    private static string GhPath()
    {
        foreach (var dir in (Environment.GetEnvironmentVariable("PATH") ?? "").Split(Path.PathSeparator))
            if (dir.Length > 0 && File.Exists(Path.Combine(dir, "gh.exe"))) return Path.Combine(dir, "gh.exe");
        var installed = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "GitHub CLI", "gh.exe");
        if (File.Exists(installed)) return installed;
        throw new InvalidOperationException("GitHub CLI(gh)가 없습니다. winget install GitHub.cli 로 설치한 뒤 gh auth login 으로 로그인하세요.");
    }
    private async Task<CommandResult> Gh(params string[] args)
    {
        var result = await GitService.RunProcess(GhPath(), Service.Repository, args, false, 120);
        if (result.Code != 0) throw new InvalidOperationException("gh " + string.Join(" ", args) + "\n" + result.Display);
        return result;
    }
    private PullRequestInfo SelectedPullRequest() => pullRequests.CurrentRow?.Tag as PullRequestInfo ?? throw new InvalidOperationException("PR을 먼저 선택하세요.");

    private async Task RefreshPullRequests()
    {
        ghLogin ??= (await Gh("api", "user", "--jq", ".login")).Output.Trim();
        var json = (await Gh("pr", "list", "--state", "open", "--limit", "50", "--json",
            "number,title,author,headRefName,baseRefName,url,reviewDecision,mergeStateStatus,isDraft,statusCheckRollup,headRefOid")).Output;
        var list = PullRequestInfo.Parse(json); loading = true;
        try
        {
            pullRequests.Rows.Clear();
            foreach (var pr in list)
            {
                var row = pullRequests.Rows[pullRequests.Rows.Add($"#{pr.Number}", pr.Title, pr.Author + (pr.Author == ghLogin ? " (나)" : ""),
                    $"{pr.Head} → {pr.Base}", pr.ChecksText, pr.ReviewText, pr.MergeText)];
                row.Tag = pr;
                if (pr.Failed > 0) row.Cells[4].Style.ForeColor = Color.FromArgb(255, 140, 140);
                else if (pr.AllPassed) row.Cells[4].Style.ForeColor = Color.FromArgb(140, 220, 160);
            }
        }
        finally { loading = false; }
        var runner = await RunnerSummary();
        pullRequestStatus.Text = $"로그인: {ghLogin} · 열린 PR {list.Count}개 · 빌드 서버: {runner}";
        status.Text = "PR 목록을 읽었습니다."; Append($"PR {list.Count}개 · 빌드 서버 {runner}");
    }

    private async Task ReadPullRequest(PullRequestInfo pr)
    {
        var checks = await GitService.RunProcess(GhPath(), Service.Repository, ["pr", "checks", pr.Number.ToString()], false, 60);
        var files = await GitService.RunProcess(GhPath(), Service.Repository, ["pr", "diff", pr.Number.ToString(), "--name-only"], false, 60);
        pullRequestDetails.Text = $"#{pr.Number} {pr.Title}\r\n{pr.Url}\r\n작성자 {pr.Author} · {pr.Head} → {pr.Base} · 커밋 {pr.HeadSha[..Math.Min(7, pr.HeadSha.Length)]}\r\n" +
            $"자동 검사: {pr.ChecksText} · 검토: {pr.ReviewText} · 병합 상태: {pr.MergeText}\r\n\r\n[자동 검사]\r\n{checks.Display.Replace("\n", "\r\n")}\r\n\r\n[바뀐 파일]\r\n{files.Output.Trim().Replace("\n", "\r\n")}";
    }

    private async Task ShowPullRequestFiles()
    {
        var pr = SelectedPullRequest();
        ShowText($"PR #{pr.Number} 변경 내용", (await Gh("pr", "diff", pr.Number.ToString())).Output);
    }

    private async Task<string> RunnerSummary()
    {
        var repo = (await Gh("repo", "view", "--json", "nameWithOwner", "--jq", ".nameWithOwner")).Output.Trim();
        var online = await GitService.RunProcess(GhPath(), Service.Repository,
            ["api", $"repos/{repo}/actions/runners", "--jq", ".runners[] | \"\\(.name) \\(.status) \\(.busy)\""], false, 60);
        bool local = Process.GetProcessesByName("Runner.Listener").Length > 0;
        var text = online.Code == 0 && online.Output.Trim().Length > 0 ? online.Output.Trim().Replace("\n", " / ").Replace(" True", " 작업 중").Replace(" False", " 대기") : "등록된 빌드 서버 없음(또는 권한 없음)";
        return text + (local ? " · 이 PC에서 실행 중" : " · 이 PC에서 꺼져 있음");
    }

    // Registration token for a teammate's build PC (Tools/BuildGuard/RegisterBuildRunner.ps1). Admin only, valid one hour.
    // The token goes to the clipboard and is never written to the log.
    private async Task CreateRunnerToken()
    {
        if (!Confirm("팀원 PC를 빌드 서버로 등록할 토큰을 만듭니다.\n\n· 저장소 관리자 계정만 만들 수 있습니다.\n· 1시간 동안만 쓸 수 있습니다.\n· 등록할 팀원에게만 전달하세요(메신저 단체방·커밋·문서에 올리지 않기).")) return;
        var repo = (await Gh("repo", "view", "--json", "nameWithOwner", "--jq", ".nameWithOwner")).Output.Trim();
        var result = await GitService.RunProcess(GhPath(), Service.Repository, ["api", "-X", "POST", $"repos/{repo}/actions/runners/registration-token", "--jq", ".token"], false, 60);
        var token = result.Output.Trim();
        if (result.Code != 0 || token.Length == 0) throw new InvalidOperationException("토큰을 만들지 못했습니다. 저장소 관리자 계정으로 gh에 로그인했는지 확인하세요.");
        Clipboard.SetText(token); Append("팀원 빌드 서버 등록 토큰을 만들어 클립보드에 복사했습니다(1시간 유효, 로그에는 남기지 않음).");
        ShowMessage("팀원 빌드 서버 등록 토큰", "토큰을 클립보드에 복사했습니다(1시간 유효).\n\n토큰은 팀원에게 직접 전달하고 채팅방 · 파일에 남기지 마세요.\n\n팀원은 프로젝트 엔진 버전(.uproject의 EngineAssociation)이 깔린 PC의 저장소 폴더에서 PowerShell로 실행합니다:\n\npwsh -File \"Source Code/ProjectProject01/Tools/BuildGuard/RegisterBuildRunner.ps1\" -Token <받은 토큰> -Login <자기 GitHub 아이디>\n\n등록 뒤 그 팀원의 PR은 그 팀원 PC가 켜져 있으면 그 PC에서, 꺼져 있으면 켜진 다른 팀 빌드 PC에서 빌드됩니다. 팀 빌드 PC가 하나라도 켜져 있으면 관리자 PC는 꺼 둬도 됩니다.", false, false);
    }

    private async Task ShowRunnerStatus() { var text = await RunnerSummary(); pullRequestStatus.Text = "빌드 서버: " + text; Append("빌드 서버: " + text); }
    private async Task StartRunner()
    {
        if (Process.GetProcessesByName("Runner.Listener").Length > 0) { Append("빌드 서버가 이미 이 PC에서 실행 중입니다."); return; }
        var result = await GitService.RunProcess("schtasks", Service.Repository, ["/Run", "/TN", RunnerTask], false, 30);
        if (result.Code != 0)
        {
            var runCmd = @"C:\actions-runner\run.cmd";
            if (!File.Exists(runCmd)) throw new InvalidOperationException("빌드 서버(작업 스케줄러 '" + RunnerTask + "' 또는 C:\\actions-runner)가 이 PC에 없습니다.");
            Process.Start(new ProcessStartInfo(runCmd) { WorkingDirectory = @"C:\actions-runner", UseShellExecute = true, WindowStyle = ProcessWindowStyle.Minimized });
        }
        await Task.Delay(15000); await ShowRunnerStatus();
    }

    private async Task RerunPullRequestChecks()
    {
        var pr = SelectedPullRequest();
        var runs = (await Gh("run", "list", "--commit", pr.HeadSha, "--json", "databaseId,workflowName,status,conclusion", "--jq",
            ".[] | select(.status==\"completed\" and .conclusion!=\"success\" and .conclusion!=\"skipped\") | \"\\(.databaseId) \\(.workflowName) \\(.conclusion)\"")).Output.Trim();
        if (runs.Length == 0) { Append($"PR #{pr.Number}: 다시 돌릴 실패·취소된 검사가 없습니다."); return; }
        if (!Confirm($"PR #{pr.Number}의 실패·취소된 검사를 다시 실행합니다.\n\n{runs}")) return;
        foreach (var line in runs.Split('\n', StringSplitOptions.RemoveEmptyEntries)) Append((await Gh("run", "rerun", line.Split(' ')[0])).Display);
        status.Text = "검사를 다시 시작했습니다.";
    }

    private async Task RunUnrealBuild()
    {
        var pr = SelectedPullRequest();
        if (!Confirm($"'{pr.Head}' 브랜치로 언리얼 빌드·단위 테스트를 수동 실행합니다.\n이 PC의 빌드 서버가 측정·에디터·다른 빌드가 끝나기를 기다린 뒤 시작합니다.")) return;
        Append((await Gh("workflow", "run", BuildWorkflow, "--ref", pr.Head)).Display); status.Text = "언리얼 빌드를 요청했습니다.";
    }

    private async Task ApprovePullRequest()
    {
        var pr = SelectedPullRequest();
        if (pr.Author == ghLogin) throw new InvalidOperationException("GitHub에서는 자기 PR을 승인할 수 없습니다. 자동 검사가 모두 통과하면 바로 병합하세요.");
        if (!pr.AllPassed && !Confirm($"PR #{pr.Number}의 자동 검사가 모두 통과하지 않았습니다({pr.ChecksText}).\n그래도 승인합니까?", true)) return;
        var note = Ask($"PR #{pr.Number} 검토 승인", ("승인 메모 (변경 내용을 확인한 근거)", "Reviewed changes and checks."));
        if (note == null) return;
        Append((await Gh("pr", "review", pr.Number.ToString(), "--approve", "--body", note[0])).Display);
        await RefreshPullRequests();
    }

    private async Task ApproveWaitingRuns()
    {
        var repo = (await Gh("repo", "view", "--json", "nameWithOwner", "--jq", ".nameWithOwner")).Output.Trim();
        var waiting = (await Gh("api", $"repos/{repo}/actions/runs?status=action_required", "--jq",
            ".workflow_runs[] | \"\\(.id) \\(.name) \\(.head_branch) by \\(.actor.login) (\\(.head_repository.full_name))\"")).Output.Trim();
        if (waiting.Length == 0) { Append("승인을 기다리는 외부 기여자 실행이 없습니다."); return; }
        var lines = waiting.Split('\n', StringSplitOptions.RemoveEmptyEntries);
        if (!Confirm("외부 기여자의 PR 검사를 실행하도록 승인합니다.\n승인하면 그 PR의 코드가 GitHub 서버와(언리얼 빌드는) 이 PC의 빌드 서버에서 돌 수 있습니다.\n먼저 'PR 웹으로 열기'로 변경 내용을 확인하세요.\n\n" + waiting, true)) return;
        foreach (var line in lines) Append((await Gh("api", "-X", "POST", $"repos/{repo}/actions/runs/{line.Split(' ')[0]}/approve")).Display + $" 승인: {line}");
    }

    private async Task MergePullRequest()
    {
        var pr = SelectedPullRequest(); await RefreshPullRequests();
        pr = (pullRequests.Rows.Cast<DataGridViewRow>().Select(r => r.Tag).OfType<PullRequestInfo>().FirstOrDefault(x => x.Number == pr.Number))
            ?? throw new InvalidOperationException("PR이 더 이상 열려 있지 않습니다.");
        if (pr.Draft) throw new InvalidOperationException("초안 PR은 병합할 수 없습니다.");
        if (!pr.AllPassed) throw new InvalidOperationException($"자동 검사가 모두 통과해야 병합합니다. 지금: {pr.ChecksText}");
        if (pr.MergeState == "BEHIND") throw new InvalidOperationException("main이 앞서 나갔습니다. 브랜치 탭에서 작업 브랜치를 최신 main으로 rebase해 푸시한 뒤, 검사가 다시 통과하면 병합하세요.");
        if (pr.MergeState == "DIRTY") throw new InvalidOperationException("충돌이 있습니다. 작업 브랜치를 최신 main으로 rebase하며 충돌을 푼 뒤 다시 시도하세요.");
        if (pr.Author != ghLogin && pr.Review != "APPROVED") throw new InvalidOperationException("다른 사람의 PR은 검토 승인 뒤에 병합합니다.");
        if (!Confirm($"PR #{pr.Number} '{pr.Title}'\n{pr.Head} → {pr.Base}\n\n'Rebase and merge'로 합칩니다(병합 커밋 없음). 작업 브랜치는 지우지 않습니다.", true)) return;
        Append((await Gh("pr", "merge", pr.Number.ToString(), "--rebase", "--match-head-commit", pr.HeadSha)).Display);
        status.Text = $"PR #{pr.Number}을 병합했습니다."; await RefreshPullRequests();
    }

    // Opens a PR from the current branch into main. The branch must be pushed already and must not be main itself.
    private async Task CreatePullRequest()
    {
        var branch = await Service.CurrentBranch();
        if (string.IsNullOrEmpty(branch) || branch is "main" or "master") throw new InvalidOperationException("작업 브랜치에서 PR을 만듭니다. 브랜치 탭에서 작업 브랜치로 바꾸세요.");
        await Service.Git("fetch", "--prune", "origin");
        var upstream = await Service.Git(new[] { "rev-parse", "--abbrev-ref", branch + "@{upstream}" }, false);
        if (upstream.Code != 0) throw new InvalidOperationException($"'{branch}'가 아직 원격에 없습니다. 원격 탭에서 먼저 push하세요.");
        var ahead = (await Service.Git("rev-list", "--count", "@{upstream}..HEAD")).Output.Trim();
        if (ahead != "0") throw new InvalidOperationException($"푸시하지 않은 커밋이 {ahead}개 있습니다. 먼저 push하세요.");
        var last = (await Service.Git("log", "-1", "--format=%s")).Output.Trim();
        var answer = Ask("PR 만들기", ("제목 (이 프로젝트는 영어)", last), ("설명: 무엇을 왜 바꿨는지, 확인한 빌드·테스트·측정", ""));
        if (answer == null) return;
        if (string.IsNullOrWhiteSpace(answer[0])) throw new InvalidOperationException("제목을 입력하세요.");
        await EnableAutoMerge(await OpenPullRequest(branch, answer[0], answer[1]));
    }

    // Opens the PR in this PC's gh login (the pusher), titled with the last commit's subject and listing the branch's commits
    // unless a title and body are given. Returns the PR number.
    private async Task<int> OpenPullRequest(string branch, string? title = null, string? body = null)
    {
        await Service.Git(new[] { "fetch", "origin", "main" }, false);
        title ??= (await Service.Git("log", "-1", "--format=%s")).Output.Trim();
        if (body == null)
        {
            var commits = (await Service.Git(new[] { "log", "--reverse", "--format=- %s", "origin/main..HEAD" }, false)).Output.Trim();
            body = "Commits:\n" + (commits.Length > 0 ? commits : "- " + title) +
                "\n\nOpened by the Git manager with the push. Add what changed and why, and the builds and tests you ran.";
        }
        var created = await Gh("pr", "create", "--base", "main", "--head", branch, "--title", title, "--body", body);
        Append(created.Display);
        var number = System.Text.RegularExpressions.Regex.Match(created.Output, @"/pull/(\d+)");
        if (!number.Success) throw new InvalidOperationException("PR은 열었지만 번호를 읽지 못했습니다.\n" + created.Display);
        await RefreshPullRequests();
        return int.Parse(number.Groups[1].Value);
    }

    // Auto-merge ("Rebase and merge" once approved and the required checks pass). Failing here leaves the PR as it is.
    private async Task EnableAutoMerge(int number)
    {
        var result = await GitService.RunProcess(GhPath(), Service.Repository, ["pr", "merge", number.ToString(), "--auto", "--rebase"], false, 120);
        Append(result.Code == 0 ? $"PR #{number}: 자동 병합을 켰습니다(승인 + 필수 검사가 끝나면 Rebase and merge)."
            : $"PR #{number}: 자동 병합을 켜지 못했습니다(PR은 그대로 열려 있음, ⑥에서 직접 합칠 수 있음).\n{result.Display}");
    }

    private async Task<bool> BranchWasMerged(string branch) =>
        (await Gh("pr", "list", "--head", branch, "--state", "merged", "--json", "number", "--jq", "length")).Output.Trim() is { Length: > 0 } count && count != "0";

    // Checks, without touching the working folder, whether the selected PR's branch (or the current branch) is behind main
    // and whether merging it into the latest main would conflict (git merge-tree, git 2.38+). Asset conflicts are flagged.
    private async Task DiagnoseConflicts()
    {
        var pr = pullRequests.CurrentRow?.Tag as PullRequestInfo;
        var branch = pr?.Head ?? await Service.CurrentBranch();
        await Service.Git("fetch", "--prune", "origin");
        var refName = (await Service.Git(new[] { "rev-parse", "--verify", "--quiet", "origin/" + branch }, false)).Code == 0 ? "origin/" + branch : "HEAD";
        var counts = (await Service.Git("rev-list", "--left-right", "--count", $"origin/main...{refName}")).Output.Trim().Split('\t', ' ');
        var tree = await Service.Git(new[] { "merge-tree", "--write-tree", "--name-only", "origin/main", refName }, false);
        var lines = tree.Output.Split('\n', StringSplitOptions.RemoveEmptyEntries);
        var conflicts = tree.Code == 1 ? lines.Skip(1).TakeWhile(l => l.Trim().Length > 0).ToArray() : [];
        var assets = conflicts.Where(f => f.EndsWith(".uasset", StringComparison.OrdinalIgnoreCase) || f.EndsWith(".umap", StringComparison.OrdinalIgnoreCase)).ToArray();
        var text = $"대상: {branch} ({refName}) → main\r\nmain이 앞선 커밋: {counts[0]}개 · 이 브랜치가 앞선 커밋: {counts[^1]}개\r\n" +
            (tree.Code == 0 ? "글자 충돌: 없음 (그대로 합칠 수 있음)" : tree.Code == 1 ? $"글자 충돌: {conflicts.Length}개 파일\r\n  " + string.Join("\r\n  ", conflicts) : "진단 실패:\r\n" + tree.Display) +
            (assets.Length > 0 ? $"\r\n\r\n에셋 충돌 {assets.Length}개: 바이너리라 섞을 수 없습니다. 어느 쪽을 남길지 정하고, 다음부터는 git lfs lock으로 미리 잠그세요." : "") +
            (counts[0] != "0" ? "\r\n\r\nmain이 앞서 있습니다: 병합 전에 작업 브랜치를 최신 main으로 rebase해 푸시하고, 자동 검사가 다시 통과하는지 보세요." : "") +
            "\r\n\r\n합치면 깨지는 충돌(의미 충돌)은 PR 자동 검사(main과 합친 결과로 빌드·테스트)가 확인합니다.";
        pullRequestDetails.Text = text; Append($"충돌 진단: {branch} · 뒤처짐 {counts[0]} · 충돌 {conflicts.Length}");
    }

    private static void OpenUrl(string url) { if (string.IsNullOrEmpty(url)) throw new InvalidOperationException("열 주소가 없습니다."); Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); }
}
