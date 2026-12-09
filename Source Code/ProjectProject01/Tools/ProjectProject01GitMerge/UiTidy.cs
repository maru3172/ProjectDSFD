namespace ProjectDFSDGitManager;

// Screen tidy-up (2026-12-09, user: "UI가 전체적으로 칸도 많고 번잡해서", "나머지 칸도 정리 필요, 직관적으로도").
// Nothing is removed: the easy screen hides the window chrome it does not need, and every advanced tab gets a one-line
// "what this tab is for" header and folds its rarely used buttons behind "더 보기 ▾".
internal sealed partial class ManagerForm
{

    private bool logVisible;
    internal bool EasyChromeHidden => !location.Visible && !logShown;
    internal int FoldedButtons => advancedPages.Sum(p => Descendants(p).OfType<Button>().Count(b => RareButtons.Contains(b.Text)));
    internal int TabHeaders => advancedPages.Count(p => p.Controls.OfType<Label>().Any(l => l.Dock == DockStyle.Top && TabPurpose.ContainsKey(p.Text)));

    // One line per advanced tab, shown at its top.
    private static readonly Dictionary<string, string> TabPurpose = new()
    {
        ["에셋 보호 병합"] = "두 브랜치를 비교해 에셋(.uasset·.umap)마다 어느 쪽을 남길지 고르고, 검토 폴더에서 안전하게 병합을 준비합니다.",
        ["변경 · 커밋"] = "바뀐 파일을 하나씩 골라 스테이지에 올리고 커밋합니다. 쉬운 작업의 ③을 파일 단위로 자세히 하는 곳입니다.",
        ["커밋 이력"] = "브랜치의 커밋 기록과 각 커밋의 내용을 봅니다. 이력을 바꾸는 기능은 '더 보기'에 있습니다.",
        ["브랜치"] = "브랜치를 바꾸거나 만들고, 최신 main 위로 rebase합니다. rebase 중 충돌이 나면 여기서 계속하거나 중단합니다.",
        ["스태시"] = "커밋하지 않은 변경을 잠시 보관했다가 다시 꺼냅니다.",
        ["원격 · 태그 · LFS"] = "GitHub과 주고받기(fetch · pull · push)와 LFS 에셋 내려받기. 원격 설정과 태그는 '더 보기'에 있습니다.",
        ["작업 폴더 · 복구"] = "폴더를 하나 더 만들어 다른 브랜치를 동시에 작업(worktree)하고, 잃어버린 커밋을 찾습니다(reflog).",
        ["PR · 자동 검사"] = "PR을 만들고, 자동 검사와 승인 상태를 보고, 합칩니다. 팀원 PR 승인도 여기서 합니다.",
        ["깃 보조 기능"] = "언제부터 고장났는지 찾기(bisect)와, rebase · 충돌 해결을 돕는 기능입니다.",
        ["추가 Git 명령"] = "버튼에 없는 git 명령을 직접 실행합니다. 익숙할 때만 쓰세요.",
    };

    // Buttons folded behind "더 보기 ▾" in their row: rarely used, or they rewrite history / delete things.
    private static readonly HashSet<string> RareButtons =
    [
        "검토 폴더를 관리 대상으로 열기",
        "선택 작업 변경 버리기", "마지막 커밋 취소 · 변경 유지",
        "선택 커밋 revert", "cherry-pick", "이 커밋으로 reset", "커밋 메시지 수정", "커밋 삭제", "태그 만들기",
        "이름 변경", "브랜치 삭제", "현재 브랜치에 일반 merge", "cherry-pick / revert 계속", "cherry-pick / revert 중단",
        "선택 보관 삭제",
        "안전 강제 push", "원격 추가", "원격 주소 변경", "원격 제거", "원격 브랜치 삭제", "태그 목록", "태그 삭제", "선택 원격에 태그 push", "LFS checkout", "객체 무결성 검사",
        "worktree 정리", "미추적 파일 정리",
        "언리얼 빌드 수동 실행", "외부 기여자 실행 승인", "빌드 서버 켜기", "팀원 빌드 서버 등록 토큰",
        "저장소 자동 정리 켜기 (maintenance)",
    ];

    private void TidyAdvancedPages()
    {
        foreach (var page in advancedPages)
        {
            if (TabPurpose.TryGetValue(page.Text, out var purpose))
            {
                var header = new Label { Text = purpose, Dock = DockStyle.Top, AutoSize = false, Height = TextRenderer.MeasureText("가", Font).Height + S(14), Padding = new Padding(S(10), S(6), S(10), 0), ForeColor = Color.FromArgb(150, 165, 185) };
                page.Controls.Add(header);
                // Docking runs from the back of the z-order: keep the header at the back so it takes the top strip first.
                header.SendToBack();
            }
            FoldRareButtons(page);
        }
        MakePaneSplitters();
        BuildAdvancedLayout();
        Load += (_, _) => { ApplyButtonColors(); HighlightNav(); FitTabsIntoHost(); };
    }

    private static IEnumerable<Control> Descendants(Control parent)
    {
        foreach (Control child in parent.Controls) { yield return child; foreach (var grand in Descendants(child)) yield return grand; }
    }

    // One "더 보기" per tab: it opens every folded button of the tab at once. A button row left with nothing visible is
    // hidden too, so no row shows only a lonely toggle.
    // Buttons currently folded away. Control.Visible also reads false while the page itself is hidden, so row layout
    // decisions use this set instead.
    private readonly HashSet<Button> folded = [];
    private readonly Dictionary<TabPage, List<Action>> rowRefreshers = [];

    private void FoldRareButtons(TabPage page)
    {
        var flows = Descendants(page).OfType<FlowLayoutPanel>().ToList();
        var rare = flows.SelectMany(f => f.Controls.OfType<Button>()).Where(b => RareButtons.Contains(b.Text)).ToList();
        if (rare.Count == 0) return;
        var emptied = flows.Where(f => f.Controls.Count > 0 && f.Controls.Cast<Control>().All(c => c is Button b && RareButtons.Contains(b.Text))).ToList();
        var home = flows.FirstOrDefault(f => !emptied.Contains(f) && f.Controls.OfType<Button>().Any()) ?? flows[0];
        var more = new Button { Text = $"더 보기 ▾ ({rare.Count})", AutoSize = true, MinimumSize = new Size(S(85), S(34)), Margin = new Padding(3), FlatStyle = FlatStyle.Flat };
        var shown = false;
        void Apply()
        {
            foreach (var button in rare) { button.Visible = shown; if (shown) folded.Remove(button); else folded.Add(button); }
            foreach (var flow in emptied) flow.Visible = shown;
            more.Text = shown ? "접기 ▴" : $"더 보기 ▾ ({rare.Count})";
            if (rowRefreshers.TryGetValue(page, out var refresh)) foreach (var r in refresh) r();
        }
        // Fold/unfold in one layout pass: each Visible change would otherwise re-lay out and repaint the whole page
        // (user: "더보기 접기 누를때마다 아예 화면을 새로 렌더링하나보네").
        more.Click += (_, _) =>
        {
            shown = !shown;
            page.SuspendLayout(); foreach (var flow in flows) flow.SuspendLayout();
            try { Apply(); }
            finally { foreach (var flow in flows) flow.ResumeLayout(false); page.ResumeLayout(true); }
        };
        home.Controls.Add(more); Apply();
    }

    // Easy screen: only status, the six steps, the file list and the message. The repository row, the path line, the tab
    // strip and the log come back with "고급 기능 보기" (the log also with "로그 보기"). The tab strip is not squeezed:
    // the easy content moves into its own panel that covers the tab control, and moves back for the advanced view.
    private TableLayoutPanel? rootLayout;
    private readonly Panel centre = new() { Dock = DockStyle.Fill, Margin = Padding.Empty };
    private readonly Panel easyHost = new() { Dock = DockStyle.Fill, AutoScroll = true };

    private void MountCentre()
    {
        if (rootLayout != null || tabs.Parent is not TableLayoutPanel root) return;
        rootLayout = root;
        // Roomier tab headers and input boxes (user: "위에 칸이 너무 작잖아").
        tabs.Padding = new Point(S(12), S(6));
        var roomy = new Font(Font.FontFamily, Font.Size + 1f);
        repository.Font = roomy; easyMessage.Font = roomy; advanced.Font = roomy;
        var position = root.GetCellPosition(tabs); if (position.Row < 0) position = new TableLayoutPanelCellPosition(0, 2);
        root.Controls.Remove(tabs);
        // Advanced view: left menu + the tab control in a clipping host whose header strip is moved out of view.
        tabs.Dock = DockStyle.None; tabHost.Controls.Add(tabs); tabHost.Resize += (_, _) => FitTabsIntoHost();
        centre.Controls.Add(tabHost); centre.Controls.Add(nav); centre.Controls.Add(easyHost);
        tabHost.BringToFront(); // fill-docked controls must be in front of the left-docked menu
        root.Controls.Add(centre, position.Column, position.Row);
        easyHost.AutoScrollMinSize = easyPage?.AutoScrollMinSize ?? Size.Empty;
    }

    private void ApplyChrome()
    {
        MountCentre();
        if (rootLayout == null || easyPage == null) return;
        var advanced = showAdvanced.Checked;
        if (rootLayout.GetControlFromPosition(0, 0) is Control top) top.Visible = advanced;
        location.Visible = advanced;
        var content = (easyHost.Controls.Count > 0 ? easyHost.Controls[0] : easyPage.Controls.Count > 0 ? easyPage.Controls[0] : null);
        if (content != null)
        {
            content.Parent?.Controls.Remove(content);
            (advanced ? (Control)easyPage : easyHost).Controls.Add(content);
        }
        tabHost.Visible = nav.Visible = advanced; easyHost.Visible = !advanced;
        if (!advanced) easyHost.BringToFront(); else { tabHost.BringToFront(); FitTabsIntoHost(); HighlightNav(); }
        SetLogVisible(advanced || logVisible);
    }

    // The log box stays visible; only its row folds to height 0. (Hiding the box itself left it at a stale small height
    // when it came back, because the table did not size a re-shown control again.)
    private bool logShown = true;
    private void SetLogVisible(bool visible)
    {
        logShown = visible; output.ScrollBars = visible ? ScrollBars.Both : ScrollBars.None; // no leftover scrollbar corner when folded
        if (rootLayout is TableLayoutPanel root && root.RowStyles.Count > 3) { root.RowStyles[3] = new RowStyle(SizeType.Absolute, visible ? S(108) : 0); root.PerformLayout(); }
    }

    private Task ToggleLog()
    {
        logVisible = !logShown; SetLogVisible(logVisible || showAdvanced.Checked); return Task.CompletedTask;
    }
}
