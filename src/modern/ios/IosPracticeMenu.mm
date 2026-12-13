#include "IosPractice.hpp"
#include "ios_touch.hpp"
#include "GameManager.hpp"
#include "Spellcard.hpp"
#include <UIKit/UIKit.h>
#include <cstring>

using namespace th08;

namespace
{
NSString *Tr(NSString *en, NSString *zh, NSString *jp)
{
    const modern::ios::IosLanguage language = modern::ios::GetLanguage();
    return language == modern::ios::IOS_LANGUAGE_ZH ? zh :
           language == modern::ios::IOS_LANGUAGE_JP ? jp : en;
}

NSArray<NSString *> *Stages()
{
    return @[Tr(@"Stage 1", @"第 1 关", @"1 面"), Tr(@"Stage 2", @"第 2 关", @"2 面"),
             Tr(@"Stage 3", @"第 3 关", @"3 面"), Tr(@"Stage 4A", @"第 4A 关", @"4A 面"),
             Tr(@"Stage 4B", @"第 4B 关", @"4B 面"), Tr(@"Stage 5", @"第 5 关", @"5 面"),
             Tr(@"Stage 6A", @"第 6A 关", @"6A 面"), Tr(@"Stage 6B", @"第 6B 关", @"6B 面"), @"Extra"];
}

NSArray<NSString *> *Teams()
{
    return @[Tr(@"Reimu & Yukari", @"灵梦 & 紫", @"霊夢 & 紫"),
             Tr(@"Marisa & Alice", @"魔理沙 & 爱丽丝", @"魔理沙 & アリス"),
             Tr(@"Sakuya & Remilia", @"咲夜 & 蕾米莉亚", @"咲夜 & レミリア"),
             Tr(@"Youmu & Yuyuko", @"妖梦 & 幽幽子", @"妖夢 & 幽々子")];
}

NSArray<NSString *> *Difficulties() { return @[@"Easy", @"Normal", @"Hard", @"Lunatic", @"Extra"]; }

NSString *DefaultValue() { return Tr(@"Game default", @"游戏默认", @"ゲーム既定値"); }

NSString *SpellLabel(int id)
{
    if (id < 0) return Tr(@"Full stage", @"整关", @"ステージ全体");
    const Catk &card = g_GameManager.catkData[id];
    const size_t length = strnlen(card.spellName, sizeof(card.spellName));
    NSString *name = length ? [[NSString alloc] initWithBytes:card.spellName length:length
        encoding:CFStringConvertEncodingToNSStringEncoding(kCFStringEncodingDOSJapanese)] : nil;
    NSString *difficulty = Difficulties()[Spellcard::GetDifficultyFromSpellCard(id)];
    return name.length ? [NSString stringWithFormat:@"No. %03d · %@ · %@", id + 1, difficulty, name] :
                         [NSString stringWithFormat:@"No. %03d · %@", id + 1, difficulty];
}

UIWindow *GameWindow()
{
    for (UIWindow *window in UIApplication.sharedApplication.windows)
        if (window.isKeyWindow && window.rootViewController) return window;
    return nil;
}
bool menuOpen;
UINavigationController *floatingNavigation;
UIView *floatingHost;

void CloseFloatingPanel()
{
    [floatingNavigation willMoveToParentViewController:nil];
    [floatingNavigation.view removeFromSuperview];
    [floatingNavigation removeFromParentViewController];
    [floatingHost removeFromSuperview];
    floatingNavigation = nil;
    floatingHost = nil;
    menuOpen = false;
}
}

@interface TH08PracticeFloatingView : UIView
@property(nonatomic, weak) UIView *panel;
@property(nonatomic) CGPoint offset;
@property(nonatomic) BOOL compact;
- (void)dragPanel:(UIPanGestureRecognizer *)gesture;
@end

@implementation TH08PracticeFloatingView
- (void)layoutSubviews
{
    [super layoutSubviews];
    const CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGRect area = CGRectInset(safe, 10.0, 8.0);
    if (CGRectIsEmpty(area)) return;
    const CGFloat width = MIN(CGRectGetWidth(area), 440.0);
    const CGFloat height = MIN(CGRectGetHeight(area), self.compact ? 185.0 : 530.0);
    const CGFloat x = MIN(CGRectGetMaxX(area) - width,
        MAX(CGRectGetMinX(area), CGRectGetMidX(area) - width / 2 + self.offset.x));
    const CGFloat y = MIN(CGRectGetMaxY(area) - height,
        MAX(CGRectGetMinY(area), CGRectGetMidY(area) - height / 2 + self.offset.y));
    self.panel.frame = CGRectMake(x, y, width, height);
    self.offset = CGPointMake(x + width / 2 - CGRectGetMidX(area),
                              y + height / 2 - CGRectGetMidY(area));
}
- (void)dragPanel:(UIPanGestureRecognizer *)gesture
{
    const CGPoint translation = [gesture translationInView:self];
    self.offset = CGPointMake(self.offset.x + translation.x, self.offset.y + translation.y);
    [gesture setTranslation:CGPointZero inView:self];
    [self setNeedsLayout];
}
@end

@interface TH08PracticeChoices : UITableViewController
@property(nonatomic, copy) NSArray<NSString *> *choices;
@property(nonatomic, copy) void (^onSelect)(NSInteger);
@property(nonatomic) NSInteger selected;
@end

@implementation TH08PracticeChoices
- (NSInteger)tableView:(UITableView *)tableView numberOfRowsInSection:(NSInteger)section
{
    return self.choices.count;
}
- (UITableViewCell *)tableView:(UITableView *)tableView cellForRowAtIndexPath:(NSIndexPath *)path
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.textLabel.text = self.choices[path.row];
    cell.textLabel.numberOfLines = 0;
    cell.accessoryType = path.row == self.selected ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
    return cell;
}
- (void)tableView:(UITableView *)tableView didSelectRowAtIndexPath:(NSIndexPath *)path
{
    self.onSelect(path.row);
    [self.navigationController popViewControllerAnimated:YES];
}
@end

@interface TH08PracticeController : UITableViewController
{
    practice::Settings settings;
}
@property(nonatomic) BOOL quickPanel;
@end

@implementation TH08PracticeController
- (void)viewDidLoad
{
    [super viewDidLoad];
    const practice::Settings defaults = {STAGE1, NORMAL, SHOT_REIMU_YUKARI, -1, -1, -1, -1, -1};
    settings = defaults;
    self.title = @"thprac";
    self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:
        UIBarButtonSystemItemCancel target:self action:@selector(close)];
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:
        (self.quickPanel ? Tr(@"Retry", @"重开", @"リトライ") : Tr(@"Start", @"开始", @"開始"))
        style:UIBarButtonItemStyleDone target:self action:@selector(start)];
    self.tableView.rowHeight = UITableViewAutomaticDimension;
    self.tableView.estimatedRowHeight = 50;
}
- (void)close
{
    CloseFloatingPanel();
}
- (void)start
{
    if (self.quickPanel)
    {
        if (!practice::CanQuickRestart()) { [self close]; return; }
        practice::RequestQuickRestart();
    }
    else if (!practice::QueueStart(settings)) return;
    [self close];
}
- (NSInteger)numberOfSectionsInTableView:(UITableView *)tableView { return self.quickPanel ? 1 : 2; }
- (NSInteger)tableView:(UITableView *)tableView numberOfRowsInSection:(NSInteger)section
{
    return self.quickPanel ? 1 : 4;
}
- (NSString *)tableView:(UITableView *)tableView titleForHeaderInSection:(NSInteger)section
{
    if (self.quickPanel) return nil;
    return section == 0 ? Tr(@"Practice target", @"练习目标", @"練習対象") :
                          Tr(@"Starting resources", @"起始资源", @"初期設定");
}
- (NSString *)tableView:(UITableView *)tableView titleForFooterInSection:(NSInteger)section
{
    if (self.quickPanel) return nil;
    return section == 0 ?
        Tr(@"Select a full stage or a spell. The spell sets its own difficulty.",
           @"可练习整关或单张符卡。符卡使用自身难度。",
           @"ステージ全体またはスペルカードを選択します。スペルカードの難易度は固定です。") :
        Tr(@"Custom practice does not change scores, unlocks or replays. Spell practice uses the original life and bomb rules.",
           @"自定义练习不影响分数、解锁进度或录像。符卡练习沿用原版残机和 Bomb 规则。",
           @"記録・解禁・リプレイには反映されません。スペル練習時は原作の残機・ボム規則を使用します。");
}
- (UITableViewCell *)tableView:(UITableView *)tableView cellForRowAtIndexPath:(NSIndexPath *)path
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:nil];
    cell.textLabel.numberOfLines = 0;
    cell.detailTextLabel.numberOfLines = 0;
    if (self.quickPanel)
    {
        cell.textLabel.text = Tr(@"Restart this practice", @"用相同设置重开", @"同じ設定でやり直す");
        return cell;
    }
    cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    bool editable = true;
    if (path.section == 0)
    {
        switch (path.row)
        {
        case 0: cell.textLabel.text = Tr(@"Stage", @"关卡", @"ステージ");
                cell.detailTextLabel.text = Stages()[settings.stage]; break;
        case 1: cell.textLabel.text = Tr(@"Spell card", @"符卡", @"スペルカード");
                cell.detailTextLabel.text = SpellLabel(settings.spell); break;
        case 2: cell.textLabel.text = Tr(@"Difficulty", @"难度", @"難易度");
                cell.detailTextLabel.text = Difficulties()[settings.spell >= 0 ?
                    Spellcard::GetDifficultyFromSpellCard(settings.spell) : settings.difficulty];
                editable = settings.spell < 0 && settings.stage != EXTRASTAGE; break;
        case 3: cell.textLabel.text = Tr(@"Team", @"自机组合", @"チーム");
                cell.detailTextLabel.text = Teams()[settings.team]; break;
        }
    }
    else
    {
        NSArray *names = @[Tr(@"Extra lives", @"残机", @"残機"), Tr(@"Bombs", @"Bomb 数", @"ボム"),
                           Tr(@"Power", @"火力", @"パワー"), Tr(@"Time orbs", @"刻符", @"刻符")];
        const int values[] = {settings.lives, settings.bombs, settings.power, settings.orbs};
        cell.textLabel.text = names[path.row];
        editable = settings.spell < 0 || path.row >= 2;
        cell.detailTextLabel.text = !editable || values[path.row] < 0 ? DefaultValue() : @(values[path.row]).stringValue;
    }
    if (!editable)
    {
        cell.accessoryType = UITableViewCellAccessoryNone;
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
        cell.textLabel.textColor = UIColor.secondaryLabelColor;
    }
    return cell;
}
- (void)tableView:(UITableView *)tableView didSelectRowAtIndexPath:(NSIndexPath *)path
{
    [tableView deselectRowAtIndexPath:path animated:YES];
    if (self.quickPanel) { [self start]; return; }
    if ((path.section == 0 && path.row == 2 && (settings.spell >= 0 || settings.stage == EXTRASTAGE)) ||
        (path.section == 1 && path.row < 2 && settings.spell >= 0)) return;
    NSMutableArray<NSString *> *choices = [NSMutableArray array];
    NSMutableArray<NSNumber *> *values = [NSMutableArray array];
    int selected = -1;
    if (path.section == 0)
    {
        if (path.row == 1)
        {
            [choices addObject:SpellLabel(-1)];
            [values addObject:@(-1)];
            for (int n = 0; n < g_SpellcardCountPerStage[settings.stage]; ++n)
            {
                const int id = g_SpellcardNumbersPerStage[settings.stage][n];
                if (id < 0 || id >= SPELLCARD_COUNT_IN_GAME_SPELLCARDS ||
                    Spellcard::GetDifficultyFromSpellCard(id) > EXTRA) continue;
                [choices addObject:SpellLabel(id)];
                [values addObject:@(id)];
            }
            selected = settings.spell;
        }
        else
        {
            NSArray<NSString *> *list = path.row == 0 ? Stages() : path.row == 2 ? Difficulties() : Teams();
            const NSUInteger count = path.row == 2 ? 4 : list.count;
            for (NSUInteger n = 0; n < count; ++n)
            {
                [choices addObject:list[n]];
                [values addObject:@(n)];
            }
            selected = path.row == 0 ? settings.stage : path.row == 2 ? settings.difficulty : settings.team;
        }
    }
    else
    {
        [choices addObject:DefaultValue()];
        [values addObject:@(-1)];
        const int defaults[] = {settings.lives, settings.bombs, settings.power, settings.orbs};
        const int limits[] = {8, 8, 128, 9900};
        const int steps[] = {1, 1, 8, 100};
        selected = defaults[path.row];
        for (int n = 0; n <= limits[path.row]; n += steps[path.row])
        {
            [choices addObject:@(n).stringValue];
            [values addObject:@(n)];
        }
    }
    TH08PracticeChoices *picker = [[TH08PracticeChoices alloc] initWithStyle:UITableViewStyleInsetGrouped];
    picker.title = [tableView cellForRowAtIndexPath:path].textLabel.text;
    picker.choices = choices;
    picker.selected = [values indexOfObject:@(selected)];
    __weak TH08PracticeController *weakSelf = self;
    picker.onSelect = ^(NSInteger index) {
        TH08PracticeController *controller = weakSelf;
        if (!controller) return;
        practice::Settings &s = controller->settings;
        const int value = values[index].intValue;
        if (path.section == 0)
        {
            switch (path.row)
            {
            case 0:
                s.stage = value;
                s.spell = -1;
                if (s.stage == EXTRASTAGE) s.difficulty = EXTRA;
                else if (s.difficulty == EXTRA) s.difficulty = NORMAL;
                break;
            case 1: s.spell = value; break;
            case 2: s.difficulty = value; break;
            case 3: s.team = value; break;
            }
        }
        else
        {
            int *fields[] = {&s.lives, &s.bombs, &s.power, &s.orbs};
            *fields[path.row] = value;
        }
        [controller.tableView reloadData];
    };
    [self.navigationController pushViewController:picker animated:YES];
}
@end

namespace th08
{
namespace practice
{
bool IsOpen() { return menuOpen; }

void ShowMenu()
{
    if (menuOpen || (!CanOpen() && !CanQuickRestart())) return;
    dispatch_async(dispatch_get_main_queue(), ^{
        const bool quick = CanQuickRestart();
        if (menuOpen || (!CanOpen() && !quick)) return;
        UIViewController *presenter = GameWindow().rootViewController;
        if (!presenter || presenter.presentedViewController) return;
        TH08PracticeController *controller = [[TH08PracticeController alloc] initWithStyle:UITableViewStyleInsetGrouped];
        controller.quickPanel = quick;
        UINavigationController *navigation = [[UINavigationController alloc] initWithRootViewController:controller];
        navigation.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        TH08PracticeFloatingView *overlay = [[TH08PracticeFloatingView alloc] initWithFrame:presenter.view.bounds];
        overlay.compact = quick;
        overlay.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [presenter addChildViewController:navigation];
        UIView *panel = navigation.view;
        panel.layer.cornerRadius = 13.0;
        panel.layer.borderColor = [UIColor colorWithRed:0.41 green:0.62 blue:0.84 alpha:0.9].CGColor;
        panel.layer.borderWidth = 1.0;
        panel.clipsToBounds = YES;
        overlay.panel = panel;
        [overlay addSubview:panel];
        [presenter.view addSubview:overlay];
        [navigation didMoveToParentViewController:presenter];
        UIPanGestureRecognizer *drag = [[UIPanGestureRecognizer alloc] initWithTarget:overlay
            action:@selector(dragPanel:)];
        drag.cancelsTouchesInView = NO;
        [navigation.navigationBar addGestureRecognizer:drag];
        floatingHost = overlay;
        floatingNavigation = navigation;
        menuOpen = true;
        modern::LogStartup(quick ? "thprac: opened in-game floating retry panel" :
                                   "thprac: opened in-game floating settings panel");
    });
}
}
}
