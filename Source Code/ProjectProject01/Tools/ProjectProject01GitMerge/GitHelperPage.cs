using System.Diagnostics;

namespace ProjectDFSDGitManager;

// "깃 보조 기능" tab (2026-12-08): useful git features from section 3-7 of the dev-rule draft as buttons -
// bisect (find the commit that broke something), range-diff (compare a branch before/after rebase),
// rerere (remember conflict resolutions, this repository only) and maintenance (background repository upkeep).
internal sealed partial class ManagerForm
{
    private readonly TextBox helperDetails = new() { Multiline = true, Dock = DockStyle.Fill, ReadOnly = true, ScrollBars = ScrollBars.Both, WordWrap = false,
        Text = "bisect: 문제가 생긴 커밋과 정상이던 커밋을 지정하면, 중간 커밋을 차례로 꺼내 주고 '정상/문제'를 답하면 원인 커밋을 찾습니다.\r\n" +
               "  작업 폴더의 파일이 바뀌므로 측정·빌드·에디터가 도는 중에는 막습니다. 길게 볼 때는 '작업 폴더 · 복구' 탭에서 worktree를 만들어 그 폴더에서 하세요.\r\n" +
               "range-diff: rebase한 브랜치를 원격에 올라간 이전 버전과 커밋 단위로 비교합니다(내용이 그대로인지 확인).\r\n" +
               "rerere: 한 번 푼 충돌 해결을 기억했다가 같은 충돌에 다시 씁니다. 이 저장소에만 켭니다(--local).\r\n" +
               "maintenance: 저장소를 백그라운드에서 정리해 fetch·status를 빠르게 합니다. 전역 설정과 Windows 예약 작업을 바꾸므로 확인 뒤에 켭니다." };

    private void BuildGitHelperPage()
    {
        var page = Page("깃 보조 기능"); var layout = PageLayout(3);
        layout.RowStyles.Add(new(SizeType.AutoSize)); layout.RowStyles.Add(new(SizeType.AutoSize)); layout.RowStyles.Add(new(SizeType.Percent, 100));
        var bisect = Flow();
        bisect.Controls.Add(Button("bisect 시작", BisectStart));
        bisect.Controls.Add(Button("이 커밋 정상", () => BisectMark("good")));
        bisect.Controls.Add(Button("이 커밋 문제", () => BisectMark("bad")));
        bisect.Controls.Add(Button("이 커밋 건너뛰기", () => BisectMark("skip")));
        bisect.Controls.Add(Button("bisect 기록 보기", () => ReadCommand(["bisect", "log"])));
        bisect.Controls.Add(Button("bisect 끝내기", BisectReset));
        var other = Flow();
        other.Controls.Add(Button("rebase 전후 비교 (range-diff)", RangeDiff));
        other.Controls.Add(Button("충돌 해결 기억 켜기 (rerere)", EnableRerere));
        other.Controls.Add(Button("저장소 자동 정리 켜기 (maintenance)", EnableMaintenance));
        layout.Controls.Add(bisect, 0, 0); layout.Controls.Add(other, 0, 1); layout.Controls.Add(helperDetails, 0, 2); page.Controls.Add(layout);
    }

    private static void RefuseWhileBuildingOrMeasuring()
    {
        var names = new[] { "UnrealEditor", "UnrealEditor-Cmd", "UnrealBuildTool", "UbaHost", "LiveCodingConsole" };
        if (names.Any(n => Process.GetProcessesByName(n).Length > 0))
            throw new InvalidOperationException("에디터·측정·빌드가 도는 중에는 작업 폴더의 파일을 바꾸는 bisect를 하지 않습니다. 끝난 뒤에 하거나, '작업 폴더 · 복구' 탭에서 worktree를 만들어 그 폴더를 관리 대상으로 연 뒤 하세요.");
    }

    private async Task BisectStart()
    {
        RefuseWhileBuildingOrMeasuring();
        var dirty = (await Service.Git("status", "--porcelain", "--untracked-files=no")).Output.Trim();
        if (dirty.Length > 0) throw new InvalidOperationException("커밋하지 않은 변경이 있습니다. 커밋하거나 스태시 탭에서 임시 보관한 뒤 시작하세요.");
        var answer = Ask("bisect 시작", ("문제가 있는 커밋 (보통 HEAD)", "HEAD"), ("정상이던 커밋 (해시·태그·브랜치)", ""));
        if (answer == null) return;
        if (string.IsNullOrWhiteSpace(answer[1])) throw new InvalidOperationException("정상이던 커밋을 입력하세요.");
        if (!Confirm($"문제: {answer[0]}\n정상: {answer[1]}\n\n중간 커밋을 차례로 작업 폴더에 꺼냅니다. 각 커밋을 확인한 뒤 '정상/문제'를 누르세요. 끝나면 'bisect 끝내기'로 원래 브랜치로 돌아갑니다.")) return;
        Append((await Service.Git("bisect", "start", answer[0].Trim(), answer[1].Trim())).Display);
        helperDetails.Text = (await Service.Git(new[] { "log", "-1", "--format=지금 확인할 커밋: %h %s (%ad)", "--date=local" }, false)).Output;
        status.Text = "bisect 진행 중 · 이 커밋을 확인하고 정상/문제를 누르세요.";
    }

    private async Task BisectMark(string verdict)
    {
        RefuseWhileBuildingOrMeasuring();
        var result = await Service.Git(new[] { "bisect", verdict }, false);
        Append(result.Display);
        var found = result.Output.Contains("is the first bad commit");
        helperDetails.Text = found ? "원인 커밋을 찾았습니다:\r\n" + result.Output.Replace("\n", "\r\n") + "\r\n'bisect 끝내기'로 원래 브랜치로 돌아가세요."
            : (await Service.Git(new[] { "log", "-1", "--format=지금 확인할 커밋: %h %s (%ad)", "--date=local" }, false)).Output + "\r\n" + result.Output.Replace("\n", "\r\n");
        status.Text = found ? "원인 커밋을 찾았습니다." : "다음 커밋을 확인하세요.";
    }

    private async Task BisectReset()
    {
        if (!Confirm("bisect를 끝내고 시작 전 브랜치로 돌아갑니다.")) return;
        Append((await Service.Git(new[] { "bisect", "reset" }, false)).Display); helperDetails.Text = "bisect를 끝냈습니다."; await RefreshRepository(Service.Repository);
    }

    private async Task RangeDiff()
    {
        var branch = await Service.CurrentBranch();
        var upstream = await Service.Git(new[] { "rev-parse", "--abbrev-ref", "@{upstream}" }, false);
        if (string.IsNullOrEmpty(branch) || upstream.Code != 0) throw new InvalidOperationException("원격에 올라간 작업 브랜치에서 씁니다(원격 버전과 지금 버전을 비교).");
        await Service.Git("fetch", "origin");
        var result = await Service.Git(new[] { "range-diff", "origin/main...@{upstream}", "origin/main...HEAD" }, false);
        ShowText($"{branch}: 원격 버전 ↔ 지금 버전 (rebase 전후)", result.Display.Length > 0 ? result.Display : "차이가 없습니다.");
    }

    private async Task EnableRerere()
    {
        var now = (await Service.Git(new[] { "config", "--local", "--get", "rerere.enabled" }, false)).Output.Trim();
        if (now == "true") { Append("이 저장소에서 rerere가 이미 켜져 있습니다."); return; }
        if (!Confirm("이 저장소에만(--local) 충돌 해결 기억(rerere)을 켭니다.\n기억한 해결은 자동으로 스테이지하지 않습니다(rerere.autoUpdate=false). 적용 결과는 직접 확인한 뒤 스테이지하세요.")) return;
        await Service.Git("config", "--local", "rerere.enabled", "true"); await Service.Git("config", "--local", "rerere.autoUpdate", "false");
        Append("rerere 켜짐 (이 저장소, 자동 스테이지 안 함)."); status.Text = "충돌 해결 기억을 켰습니다.";
    }

    private async Task EnableMaintenance()
    {
        if (!Confirm("저장소 자동 정리(git maintenance start)를 켭니다.\n\n바뀌는 것:\n- 전역 git 설정(~/.gitconfig)에 이 저장소가 maintenance 대상으로 등록됩니다.\n- Windows 작업 스케줄러에 git 정리 작업(매시간·매일·매주)이 생깁니다.\n\n규칙상 전역 설정 변경이라 본인 확인이 필요합니다. 끄려면 'git maintenance stop'(추가 Git 명령 탭).", true)) return;
        Append((await Service.Git(new[] { "maintenance", "start" }, false)).Display); status.Text = "저장소 자동 정리를 켰습니다.";
    }
}
