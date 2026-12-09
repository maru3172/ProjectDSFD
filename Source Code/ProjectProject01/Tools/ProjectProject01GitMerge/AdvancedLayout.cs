namespace ProjectDFSDGitManager;

// Advanced view layout (2026-12-09, user: "고급 기능쪽도 UI와 버튼 조정이 필요", choice "왼쪽 메뉴 + 묶음",
// "고급 기능 하나하나 세부 들어가 버튼하고 UI 보는거하고 쉽게 사용할 수 있게").
// - A left menu in five groups replaces the row of eleven tabs (the TabControl stays; its header strip is pushed out
//   of view inside a clipping host, so every page and every existing reference keeps working).
// - Inside each page the buttons are ordered and split into rows "보기 / 바꾸기 / 조심" with a small label in front;
//   the usual action is blue, anything that deletes or rewrites history is red.
// - Every button explains itself in a tooltip.
internal sealed partial class ManagerForm
{
    private readonly Panel nav = new() { Dock = DockStyle.Left, Padding = new Padding(0, 0, 0, 0) };
    private readonly Panel tabHost = new() { Dock = DockStyle.Fill, Margin = Padding.Empty };
    private readonly ToolTip tips = new() { AutoPopDelay = 20000, InitialDelay = 400, ReshowDelay = 100, ShowAlways = true };
    private readonly Dictionary<TabPage, Button> navButtons = [];
    private readonly Dictionary<Button, char> buttonKinds = [];
    internal int NavItems => navButtons.Count;

    // Paint the whole window off-screen and show it at once (WS_EX_COMPOSITED): no flicker when folding buttons,
    // switching screens or resizing.
    protected override CreateParams CreateParams { get { var p = base.CreateParams; p.ExStyle |= 0x02000000; return p; } }

    private static readonly (string Group, string[] Pages)[] NavGroups =
    [
        ("", ["쉬운 작업"]),
        ("작업", ["변경 · 커밋", "스태시"]),
        ("기록", ["커밋 이력"]),
        ("브랜치 · 원격", ["브랜치", "원격 · 태그 · LFS", "작업 폴더 · 복구"]),
        ("합치기 · PR", ["PR · 자동 검사", "에셋 보호 병합"]),
        ("도구", ["깃 보조 기능", "추가 Git 명령"]),
    ];

    // v = 보기(바꾸지 않음), c = 바꾸기, p = 바꾸기 중 이 화면의 주된 일(파랑), d = 조심(지우거나 이력을 바꿈, 빨강)
    private static readonly Dictionary<string, (char Kind, string Tip)> ButtonInfo = new()
    {
        ["찾아보기"] = ('v', "관리할 저장소 폴더를 고릅니다."),
        ["새로고침"] = ('v', "저장소 상태(브랜치, 바뀐 파일, 이력)를 다시 읽습니다."),
        ["복제"] = ('c', "원격 저장소를 새 폴더로 받아 옵니다(git clone)."),
        ["새 저장소"] = ('c', "빈 폴더에 새 Git 저장소를 만듭니다(git init)."),
        ["⇄"] = ('v', "가져올 브랜치와 대상 브랜치를 서로 바꿉니다."),
        ["브랜치 비교"] = ('v', "두 브랜치를 비교해 에셋(.uasset·.umap)마다 어느 쪽을 남길지 판정합니다. 파일은 바꾸지 않습니다."),
        ["보고서 열기"] = ('v', "마지막 비교 결과 보고서를 엽니다."),
        ["선택대로 병합 준비"] = ('p', "표에서 고른 대로 별도 검토 폴더에 병합 결과를 만듭니다. 지금 작업 폴더는 건드리지 않습니다."),
        ["검토 폴더 열기"] = ('v', "병합 준비로 만든 검토 폴더를 탐색기로 엽니다."),
        ["검토 폴더를 관리 대상으로 열기"] = ('c', "검토 폴더를 이 도구의 관리 대상으로 바꿉니다(위쪽 저장소 칸이 바뀜)."),
        ["선택 스테이지"] = ('c', "목록에서 고른 파일을 커밋할 목록(스테이지)에 올립니다."),
        ["전체 스테이지"] = ('c', "바뀐 파일을 모두 스테이지에 올립니다. 빌드 결과물이 섞이지 않았는지 먼저 확인하세요."),
        ["선택 스테이지 취소"] = ('c', "고른 파일을 스테이지에서 내립니다. 파일 내용은 그대로입니다."),
        ["선택 변경 비교"] = ('v', "고른 파일이 무엇이 바뀌었는지 봅니다."),
        ["선택 작업 변경 버리기"] = ('d', "고른 파일의 커밋하지 않은 변경을 지웁니다. 되돌릴 수 없습니다."),
        ["커밋 만들기 / 수정"] = ('p', "스테이지에 올린 파일을 커밋합니다. 'amend'를 체크하면 마지막 커밋을 고칩니다(푸시 전에만)."),
        ["마지막 커밋 취소 · 변경 유지"] = ('d', "마지막 커밋만 없애고 내용은 스테이지에 남깁니다. 푸시한 커밋에는 쓰지 마세요."),
        ["이력 보기"] = ('v', "고른 브랜치의 커밋 기록을 불러옵니다."),
        ["선택 커밋 revert"] = ('d', "고른 커밋을 되돌리는 새 커밋을 만듭니다. 이 프로젝트 규칙상 쓰지 않습니다(필요하면 먼저 상의)."),
        ["cherry-pick"] = ('c', "고른 커밋의 변경을 지금 브랜치에 복사해 붙입니다."),
        ["이 커밋으로 reset"] = ('d', "지금 브랜치를 고른 커밋으로 되돌립니다. hard면 커밋하지 않은 변경이 사라집니다."),
        ["커밋 메시지 수정"] = ('c', "마지막 커밋의 메시지만 고칩니다(푸시 전에만)."),
        ["커밋 삭제"] = ('d', "중간 커밋을 이력에서 뺍니다. 이력이 바뀌므로 푸시 전에만."),
        ["태그 만들기"] = ('c', "고른 커밋에 이름표(태그)를 붙입니다."),
        ["그래프"] = ('v', "브랜치 갈래를 그림으로 봅니다."),
        ["커밋 변경 비교"] = ('v', "고른 커밋에서 무엇이 바뀌었는지 봅니다."),
        ["선택 체크아웃"] = ('p', "고른 브랜치로 바꿉니다. 커밋하지 않은 변경이 있으면 막습니다."),
        ["새 브랜치"] = ('p', "새 브랜치를 만듭니다(바꾸지는 않음). 이름은 <분류>/<영역><순번>."),
        ["이름 변경"] = ('c', "로컬 브랜치 이름을 바꿉니다."),
        ["브랜치 삭제"] = ('d', "로컬 브랜치를 지웁니다. 합치지 않은 커밋이 있으면 force가 필요합니다."),
        ["현재 브랜치에 일반 merge"] = ('d', "고른 브랜치를 지금 브랜치에 병합 커밋으로 합칩니다. main에는 쓰지 않습니다(3-way 병합 금지)."),
        ["현재 브랜치 rebase"] = ('p', "지금 브랜치를 고른 브랜치(보통 origin/main) 위로 옮깁니다. 충돌이 나면 아래 '계속/중단'."),
        ["merge / rebase 계속"] = ('c', "충돌을 고친 뒤 진행 중인 rebase·merge를 이어 갑니다."),
        ["merge / rebase 중단"] = ('d', "진행 중인 rebase·merge를 그만두고 시작 전으로 돌아갑니다."),
        ["cherry-pick / revert 계속"] = ('c', "충돌을 고친 뒤 cherry-pick·revert를 이어 갑니다."),
        ["cherry-pick / revert 중단"] = ('d', "진행 중인 cherry-pick·revert를 그만둡니다."),
        ["변경 임시 보관"] = ('p', "커밋하지 않은 변경을 잠시 치워 둡니다(git stash)."),
        ["선택 내용 보기"] = ('v', "고른 보관 내용이 무엇인지 봅니다."),
        ["적용 · 보관 유지"] = ('c', "고른 보관 내용을 다시 꺼내고, 보관 목록에도 남겨 둡니다."),
        ["적용 · 보관 제거"] = ('c', "고른 보관 내용을 다시 꺼내고 목록에서 지웁니다."),
        ["선택 보관 삭제"] = ('d', "고른 보관 내용을 버립니다. 되돌릴 수 없습니다."),
        ["fetch"] = ('p', "원격의 최신 정보를 받아 옵니다. 작업 파일은 바꾸지 않습니다."),
        ["pull · fast-forward"] = ('p', "원격 변경을 빨리 감기로만 받습니다. 갈라져 있으면 멈춥니다(병합 커밋 안 만듦)."),
        ["push"] = ('p', "지금 브랜치의 커밋을 원격에 올립니다."),
        ["안전 강제 push"] = ('d', "원격 이력을 내 이력으로 덮어씁니다. 이 프로젝트에서는 승인 없이 쓰지 않습니다."),
        ["원격 추가"] = ('c', "새 원격 주소를 등록합니다."),
        ["원격 주소 변경"] = ('c', "고른 원격의 주소를 바꿉니다."),
        ["원격 제거"] = ('d', "고른 원격 설정을 지웁니다(서버 저장소는 그대로)."),
        ["원격 브랜치 삭제"] = ('d', "서버의 브랜치를 지웁니다. 다른 사람에게도 사라집니다."),
        ["태그 목록"] = ('v', "태그 목록을 봅니다."),
        ["태그 삭제"] = ('d', "로컬 태그를 지웁니다."),
        ["선택 원격에 태그 push"] = ('c', "태그를 원격에 올립니다."),
        ["LFS 상태"] = ('v', "LFS로 관리하는 에셋 상태를 봅니다."),
        ["LFS pull"] = ('p', "LFS 에셋 실제 파일을 내려받습니다."),
        ["LFS checkout"] = ('c', "내려받은 LFS 에셋을 작업 폴더에 채웁니다."),
        ["객체 무결성 검사"] = ('v', "저장소 데이터가 깨지지 않았는지 검사합니다(git fsck)."),
        ["worktree 추가"] = ('p', "폴더를 하나 더 만들어 다른 브랜치를 동시에 작업합니다."),
        ["선택 폴더 열기"] = ('v', "고른 작업 폴더를 탐색기로 엽니다."),
        ["선택 폴더 관리"] = ('c', "고른 작업 폴더를 이 도구의 관리 대상으로 엽니다."),
        ["선택 worktree 제거"] = ('d', "고른 작업 폴더를 지웁니다(커밋 안 한 변경이 있으면 Git이 거부). 브랜치는 남습니다."),
        ["worktree 정리"] = ('c', "직접 지운 작업 폴더의 기록을 정리합니다."),
        ["reflog 확인"] = ('v', "최근 브랜치 이동 기록을 봅니다. 잃어버린 커밋을 찾을 때 씁니다."),
        ["미추적 파일 정리"] = ('d', "Git이 모르는 파일을 지웁니다. 지울 목록을 먼저 보여 줍니다."),
        ["명령 실행"] = ('c', "입력한 git 명령을 실행합니다. 익숙할 때만 쓰세요."),
        ["PR 새로고침"] = ('v', "열린 PR, 자동 검사, 승인 상태, 빌드 서버 상태를 다시 읽습니다."),
        ["PR 만들기"] = ('p', "지금 브랜치 → main PR을 엽니다. 먼저 push해야 합니다."),
        ["충돌 미리 진단"] = ('v', "합치면 충돌할 파일과 main보다 뒤처진 정도를 미리 봅니다. 작업 폴더는 그대로."),
        ["PR 웹으로 열기"] = ('v', "고른 PR을 브라우저로 엽니다."),
        ["변경 파일 보기"] = ('v', "고른 PR이 바꾼 내용을 봅니다. 승인 전에 꼭 보세요."),
        ["검사 다시 실행"] = ('c', "실패하거나 취소된 자동 검사만 다시 돌립니다."),
        ["언리얼 빌드 수동 실행"] = ('c', "고른 PR의 브랜치로 언리얼 빌드·테스트를 강제로 돌립니다."),
        ["검토 승인"] = ('p', "팀원 PR을 승인합니다(자기 PR은 불가)."),
        ["외부 기여자 실행 승인"] = ('d', "외부인 PR의 검사를 실행하게 허락합니다. 그 코드가 빌드 PC에서 돕니다. 내용을 먼저 보세요."),
        ["병합 (Rebase and merge)"] = ('p', "고른 PR을 Rebase and merge로 합칩니다. 검사 통과·최신 main·승인(팀원 PR)일 때만."),
        ["빌드 서버 상태"] = ('v', "팀 빌드 PC가 켜져 있는지 봅니다."),
        ["빌드 서버 켜기"] = ('c', "이 PC의 빌드 서버를 켭니다."),
        ["팀원 빌드 서버 등록 토큰"] = ('c', "팀원 PC를 빌드 서버로 등록할 1시간짜리 토큰을 만듭니다(관리자만)."),
        ["bisect 시작"] = ('p', "문제 커밋과 정상 커밋을 정하고 원인 커밋 찾기를 시작합니다."),
        ["이 커밋 정상"] = ('c', "지금 꺼낸 커밋은 정상이라고 표시합니다."),
        ["이 커밋 문제"] = ('c', "지금 꺼낸 커밋에 문제가 있다고 표시합니다."),
        ["이 커밋 건너뛰기"] = ('c', "확인할 수 없는 커밋을 건너뜁니다."),
        ["bisect 기록 보기"] = ('v', "지금까지 표시한 기록을 봅니다."),
        ["bisect 끝내기"] = ('c', "찾기를 끝내고 원래 브랜치로 돌아갑니다. 반드시 눌러 마무리하세요."),
        ["rebase 전후 비교 (range-diff)"] = ('v', "rebase 전(원격)과 후(지금) 커밋 내용을 비교합니다."),
        ["충돌 해결 기억 켜기 (rerere)"] = ('c', "한 번 푼 충돌을 기억해 같은 충돌에 다시 씁니다(이 저장소만)."),
        ["저장소 자동 정리 켜기 (maintenance)"] = ('c', "백그라운드 정리를 켭니다. 전역 설정과 예약 작업이 바뀝니다."),
        ["로그 복사"] = ('v', "아래 로그 내용을 클립보드로 복사합니다."),
        ["① 최신 받기"] = ('p', "원격 정보를 받고, main에 있으면 main을 최신으로 맞춥니다."),
        ["② 새 작업 시작"] = ('p', "최신 main에서 새 작업 브랜치를 만들고 그 브랜치로 바꿉니다."),
        ["③ 저장하기 (커밋)"] = ('p', "아래 목록에서 체크한 파일만 커밋합니다."),
        ["④ 올리기 (push)"] = ('p', "작업 브랜치를 원격에 올립니다."),
        ["⑤ PR 만들기"] = ('p', "작업 브랜치 → main PR을 엽니다."),
        ["⑥ 검사 · 승인 · 합치기"] = ('p', "막힌 이유를 알려 주고, 조건이 되면 합칩니다."),
        ["상태 새로고침"] = ('v', "지금 브랜치와 바뀐 파일을 다시 읽습니다."),
        ["팀원 PR 검토하기"] = ('v', "검토할 팀원 PR을 보여 주고 PR 화면으로 갑니다."),
        ["사용 가이드 열기"] = ('v', "팀 Git 가이드(HTML)를 엽니다."),
        ["로그 보기"] = ('v', "아래 로그 칸을 켜고 끕니다."),
    };

    private static readonly Color Blue = Color.FromArgb(37, 84, 160), BlueBorder = Color.FromArgb(70, 120, 200);
    private static readonly Color Red = Color.FromArgb(104, 38, 38), RedBorder = Color.FromArgb(160, 70, 70);

    private void BuildAdvancedLayout()
    {
        // Tooltips and kinds for every known button in the window.
        // The window is not assembled yet: walk the root layout and every page (advanced pages may be detached later).
        var scope = new List<Control> { tabs.Parent ?? tabs }; scope.AddRange(advancedPages); if (easyPage != null) scope.Add(easyPage);
        foreach (var button in scope.SelectMany(Descendants).OfType<Button>().Distinct())
            if (ButtonInfo.TryGetValue(button.Text, out var info)) { tips.SetToolTip(button, info.Tip); buttonKinds[button] = info.Kind; }
        foreach (var page in advancedPages) GroupButtons(page);
        BuildNav();
    }

    // Reorders each button row as 보기 → 바꾸기 → 조심 and starts a new line with a small label for each kind.
    private void GroupButtons(TabPage page)
    {
        foreach (var flow in Descendants(page).OfType<FlowLayoutPanel>().ToList())
        {
            var buttons = flow.Controls.OfType<Button>().Where(b => buttonKinds.ContainsKey(b)).ToList();
            if (buttons.Count < 3) continue;
            var others = flow.Controls.Cast<Control>().Where(c => c is not System.Windows.Forms.Button known || !buttonKinds.ContainsKey(known)).ToList();
            var more = others.OfType<Button>().FirstOrDefault(b => b.Text.StartsWith("더 보기"));
            if (more != null) others.Remove(more);
            flow.SuspendLayout(); flow.Controls.Clear();
            foreach (var c in others) flow.Controls.Add(c);
            var rows = new List<(Label Label, List<Button> Group)>();
            foreach (var kind in new[] { 'v', 'c', 'd' })
            {
                var group = buttons.Where(b => (buttonKinds[b] == 'p' ? 'c' : buttonKinds[b]) == kind).OrderBy(b => buttonKinds[b] == 'p' ? 0 : 1).ToList();
                if (group.Count == 0) continue;
                var label = new Label { Text = kind switch { 'v' => "보기", 'c' => "바꾸기", _ => "조심" }, AutoSize = false, Width = S(64), Height = S(34), TextAlign = ContentAlignment.MiddleLeft, Margin = new Padding(3, 3, 0, 3), ForeColor = kind == 'd' ? Color.FromArgb(230, 140, 140) : Color.FromArgb(150, 165, 185) };
                flow.Controls.Add(label); foreach (var b in group) flow.Controls.Add(b);
                rows.Add((label, group));
            }
            if (more != null) flow.Controls.Add(more);
            // Each shown row starts on a new line; a row whose buttons are all folded disappears with its label.
            // Line breaks go after the last *shown* control before the row (a break on a hidden control is ignored).
            void Refresh()
            {
                foreach (Control c in flow.Controls) flow.SetFlowBreak(c, false);
                Control? before = others.LastOrDefault();
                foreach (var (label, group) in rows)
                {
                    var shownButtons = group.Where(b => !folded.Contains(b)).ToList();
                    label.Visible = shownButtons.Count > 0;
                    if (shownButtons.Count == 0) continue;
                    if (before != null) flow.SetFlowBreak(before, true);
                    before = shownButtons[^1];
                }
            }
            if (!rowRefreshers.TryGetValue(page, out var list)) rowRefreshers[page] = list = [];
            list.Add(Refresh); Refresh();
            flow.ResumeLayout();
        }
    }

    // Colours go on after every theme pass (the theme resets buttons to grey).
    private void ApplyButtonColors()
    {
        foreach (var (button, kind) in buttonKinds)
        {
            if (kind == 'p') { button.BackColor = Blue; button.FlatAppearance.BorderColor = BlueBorder; }
            else if (kind == 'd') { button.BackColor = Red; button.FlatAppearance.BorderColor = RedBorder; }
        }
    }

    private void BuildNav()
    {
        var line = TextRenderer.MeasureText("가", Font).Height;
        nav.Width = S(210);
        var list = new FlowLayoutPanel { Dock = DockStyle.Fill, FlowDirection = FlowDirection.TopDown, WrapContents = false, AutoScroll = true, Padding = new Padding(S(6), S(4), S(6), S(4)) };
        foreach (var (group, names) in NavGroups)
        {
            if (group.Length > 0) list.Controls.Add(new Label { Text = group, AutoSize = false, Width = S(190), Height = line + S(6), TextAlign = ContentAlignment.BottomLeft, ForeColor = Color.FromArgb(130, 145, 165), Margin = new Padding(0, S(4), 0, 0) });
            foreach (var name in names)
            {
                var page = tabs.TabPages.Cast<TabPage>().Concat(advancedPages).FirstOrDefault(p => p.Text == name) ?? (name == "쉬운 작업" ? easyPage : null);
                if (page == null || navButtons.ContainsKey(page)) continue;
                var item = new Button { Text = (name == "쉬운 작업" ? "★ " : "   ") + name, AutoSize = false, Width = S(190), Height = line + S(8), TextAlign = ContentAlignment.MiddleLeft, FlatStyle = FlatStyle.Flat, Margin = new Padding(0, 0, 0, 0) };
                item.FlatAppearance.BorderSize = 0;
                item.Click += (_, _) => { if (tabs.TabPages.Contains(page)) tabs.SelectedTab = page; };
                if (TabPurpose.TryGetValue(name, out var purpose)) tips.SetToolTip(item, purpose);
                navButtons[page] = item; list.Controls.Add(item);
            }
        }
        nav.Controls.Add(list);
        tabs.SelectedIndexChanged += (_, _) => HighlightNav();
    }

    private void HighlightNav()
    {
        foreach (var (page, item) in navButtons)
        {
            var on = tabs.SelectedTab == page;
            item.BackColor = on ? Color.FromArgb(48, 79, 120) : Color.FromArgb(24, 28, 33);
            item.Font = new Font(Font, on ? FontStyle.Bold : FontStyle.Regular);
        }
    }

    // Hides the tab header strip by placing the tab control so that only its page area shows inside tabHost.
    private void FitTabsIntoHost()
    {
        if (tabs.Parent != tabHost) return;
        for (int pass = 0; pass < 2; pass++)
        {
            var area = tabs.DisplayRectangle;
            var extraW = tabs.Width - area.Width; var extraH = tabs.Height - area.Height;
            tabs.SetBounds(-area.Left, -area.Top, tabHost.ClientSize.Width + extraW, tabHost.ClientSize.Height + extraH);
        }
    }
}
