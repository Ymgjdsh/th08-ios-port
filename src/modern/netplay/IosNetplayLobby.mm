#include "IosNetplay.hpp"

#import <UIKit/UIKit.h>
#import <MultipeerConnectivity/MultipeerConnectivity.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netdb.h>
#include <net/if.h>
#include <unistd.h>

using namespace th08;

namespace th08 { namespace modern { void LogStartup(const char *phase); } }

@interface TH08OnlineLauncherController : UITableViewController <UIAdaptivePresentationControllerDelegate>
- (void)refreshStatus;
@end

@interface TH08LobbyTransport : NSObject <MCSessionDelegate, MCNearbyServiceAdvertiserDelegate,
    MCNearbyServiceBrowserDelegate, NSNetServiceBrowserDelegate, NSNetServiceDelegate>
@property(nonatomic, strong) MCSession *session;
@property(nonatomic, strong) MCNearbyServiceAdvertiser *advertiser;
@property(nonatomic, strong) MCNearbyServiceBrowser *nearbyBrowser;
@property(nonatomic, strong) NSNetService *publication;
@property(nonatomic, strong) NSNetServiceBrowser *lanBrowser;
@property(nonatomic, strong) NSNetService *resolving;
@property(nonatomic, strong) NSMutableArray<NSNetService *> *rooms;
@property(nonatomic, strong) MCPeerID *invitedPeer;
@property(nonatomic, strong) MCPeerID *localPeer;
@property(nonatomic, strong) MCPeerID *expectedPeer;
@property(nonatomic) BOOL nearbyHost;
@property(nonatomic) NSTimeInterval discoveryStarted;
@property(nonatomic) NSTimeInterval invitationStarted;
@property(nonatomic) NSTimeInterval retryAt;
@property(nonatomic) NSTimeInterval nextSendWarning;
@property(nonatomic) int bridge;
@property(nonatomic) u16 gamePort;
@property(nonatomic) u8 team;
@property(nonatomic) u16 delay;
@property(nonatomic, copy) NSString *issue;
@property(nonatomic, copy) NSString *activity;
@property(nonatomic, copy) NSString *hostAddress;
@end

namespace
{
TH08LobbyTransport *transport;
__weak TH08OnlineLauncherController *launcher;
u8 selectedTeam;
u8 selectedDifficulty = 1;
u16 selectedDelay = 4;
NSInteger selectedMode;
NSString *directAddress;
NSString *relayAddress;
NSString *relayRoom;
const u16 GamePort = 38008;
const u16 RelayPort = 3478;
NSString *const LanType = @"_th08-lan._udp.";
NSString *const NearbyType = @"th08-nearby";

UIViewController *Presenter()
{
    for (UIWindow *window in UIApplication.sharedApplication.windows)
    {
        if (!window.isKeyWindow || !window.rootViewController) continue;
        UIViewController *controller = window.rootViewController;
        while (controller.presentedViewController) controller = controller.presentedViewController;
        return controller;
    }
    return nil;
}

void Present(NSString *title, NSString *message)
{
    UIAlertController *dialog = [UIAlertController alertControllerWithTitle:title
        message:message preferredStyle:UIAlertControllerStyleAlert];
    [dialog addAction:[UIAlertAction actionWithTitle:@"好" style:UIAlertActionStyleCancel handler:nil]];
    [Presenter() presentViewController:dialog animated:YES completion:nil];
}

void Log(NSString *message)
{
    modern::LogStartup([[NSString stringWithFormat:@"netplay: %@", message] UTF8String]);
}

NSString *LocalAddress()
{
    ifaddrs *list = nullptr;
    if (getifaddrs(&list) != 0) return nil;
    NSString *address = nil;
    for (ifaddrs *item = list; item; item = item->ifa_next)
    {
        if (!item->ifa_addr || item->ifa_addr->sa_family != AF_INET ||
            !(item->ifa_flags & IFF_UP) || (item->ifa_flags & IFF_LOOPBACK)) continue;
        const sockaddr_in *endpoint = reinterpret_cast<const sockaddr_in *>(item->ifa_addr);
        char ip[INET_ADDRSTRLEN];
        if (!inet_ntop(AF_INET, &endpoint->sin_addr, ip, sizeof(ip))) continue;
        if (!address) address = @(ip);
        if (strcmp(item->ifa_name, "en0") == 0) { address = @(ip); break; }
    }
    freeifaddrs(list);
    return address;
}

bool ParseEndpoint(NSString *text, u16 defaultPort, NSString **hostname, u16 *port)
{
    NSString *trimmed = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    NSArray<NSString *> *parts = [trimmed componentsSeparatedByString:@":"];
    if (!parts.count || parts.count > 2 || !parts[0].length) return false;
    int value = defaultPort;
    if (parts.count == 2)
    {
        NSScanner *scanner = [NSScanner scannerWithString:parts[1]];
        if (![scanner scanInt:&value] || !scanner.isAtEnd || value < 1 || value > 65535) return false;
    }
    *hostname = parts[0];
    *port = static_cast<u16>(value);
    return true;
}

void StartAddress(bool host, bool relay)
{
    NSString *hostname = nil;
    u16 port = relay ? RelayPort : GamePort;
    if ((!host || relay) && !ParseEndpoint(relay ? relayAddress : directAddress, port, &hostname, &port))
    {
        Present(@"Invalid address", @"Enter an IPv4 address or hostname with an optional :port.");
        return;
    }
    NSString *room = [relayRoom stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (relay && !room.length)
    {
        Present(@"Room code required", @"Both players must enter the same room code.");
        return;
    }
    netplay::Disconnect();
    TH08LobbyTransport *object = [TH08LobbyTransport new];
    transport = object;
    Log([NSString stringWithFormat:@"%@ %@ port=%u", host ? @"host" : @"join",
        relay ? @"relay" : (selectedMode == 0 ? @"lan" : @"direct"), port]);
    if (host && !relay)
    {
        if (!netplay::Host(port, selectedTeam, selectedDifficulty, false, selectedDelay))
            object.issue = @(netplay::Status());
        else
        {
            object.hostAddress = [NSString stringWithFormat:@"Host address: %@:%u", LocalAddress() ?: @"—", port];
            object.publication = [[NSNetService alloc] initWithDomain:@"local." type:LanType
                name:@"TH08" port:port];
            object.publication.delegate = object;
            [object.publication publish];
        }
        netplay::RefreshLobby();
        return;
    }

    object.activity = @"Resolving address…";
    netplay::RefreshLobby();
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        addrinfo hints = {};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;
        addrinfo *result = nullptr;
        NSString *address = nil;
        if (getaddrinfo(hostname.UTF8String, nullptr, &hints, &result) == 0)
        {
            const sockaddr_in *endpoint = reinterpret_cast<const sockaddr_in *>(result->ai_addr);
            char ip[INET_ADDRSTRLEN];
            if (inet_ntop(AF_INET, &endpoint->sin_addr, ip, sizeof(ip))) address = @(ip);
            freeaddrinfo(result);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (object != transport) return;
            object.activity = nil;
            const bool opened = address && (relay ? netplay::OpenRelay(host, address.UTF8String, port,
                room.UTF8String, selectedTeam, selectedDifficulty, selectedDelay)
                : netplay::Join(address.UTF8String, port, selectedTeam, false, selectedDelay));
            if (!opened)
                object.issue = !address ? @"Address could not be resolved." :
                    (relay ? @"Could not open relay room. Check the server and room code." : @(netplay::Status()));
            netplay::RefreshLobby();
        });
    });
}

bool OpenBridge(TH08LobbyTransport *object, bool host)
{
    const int socketFd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socketFd < 0) return false;
    sockaddr_in endpoint = {};
    endpoint.sin_family = AF_INET;
    endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t length = sizeof(endpoint);
    if (bind(socketFd, reinterpret_cast<sockaddr *>(&endpoint), length) != 0 ||
        getsockname(socketFd, reinterpret_cast<sockaddr *>(&endpoint), &length) != 0 ||
        fcntl(socketFd, F_SETFL, O_NONBLOCK) != 0)
    {
        close(socketFd);
        return false;
    }
    const bool ok = host ? netplay::Host(0, selectedTeam, selectedDifficulty, true, selectedDelay) :
        netplay::Join("127.0.0.1", ntohs(endpoint.sin_port), selectedTeam, true, selectedDelay);
    if (!ok)
    {
        close(socketFd);
        return false;
    }
    object.bridge = socketFd;
    object.gamePort = netplay::LocalPort();
    return true;
}

NSTimeInterval Now() { return NSProcessInfo.processInfo.systemUptime; }

void StartNearbyDiscovery(TH08LobbyTransport *object, bool retry)
{
    [object.advertiser stopAdvertisingPeer];
    [object.nearbyBrowser stopBrowsingForPeers];
    object.advertiser = nil;
    object.nearbyBrowser = nil;
    object.invitedPeer = nil;
    object.invitationStarted = 0;
    object.retryAt = 0;
    object.discoveryStarted = Now();
    object.session.delegate = nil;
    [object.session disconnect];
    object.session = [[MCSession alloc] initWithPeer:object.localPeer securityIdentity:nil
        encryptionPreference:MCEncryptionRequired];
    object.session.delegate = object;
    if (object.nearbyHost)
    {
        object.advertiser = [[MCNearbyServiceAdvertiser alloc] initWithPeer:object.localPeer
            discoveryInfo:nil serviceType:NearbyType];
        object.advertiser.delegate = object;
        [object.advertiser startAdvertisingPeer];
    }
    else
    {
        object.nearbyBrowser = [[MCNearbyServiceBrowser alloc] initWithPeer:object.localPeer serviceType:NearbyType];
        object.nearbyBrowser.delegate = object;
        [object.nearbyBrowser startBrowsingForPeers];
    }
    if (!object.issue)
        object.activity = object.expectedPeer ? @"Reconnecting to nearby player…" :
            (object.nearbyHost ? @"Waiting for a nearby player…" : @"Looking for nearby rooms…");
    if (retry) Log(@"Nearby discovery restarted");
    netplay::RefreshLobby();
}

void StartNearby(bool host)
{
    netplay::Disconnect();
    Log(host ? @"nearby host" : @"nearby join");
    TH08LobbyTransport *object = [TH08LobbyTransport new];
    if (!OpenBridge(object, host))
    {
        Present(@"Nearby connection failed", @(netplay::Status()));
        return;
    }
    transport = object;
    object.localPeer = [[MCPeerID alloc] initWithDisplayName:@"TH08"];
    object.nearbyHost = host;
    StartNearbyDiscovery(object, false);
}

void BrowseLan()
{
    netplay::Disconnect();
    TH08LobbyTransport *object = [TH08LobbyTransport new];
    object.team = selectedTeam;
    object.delay = selectedDelay;
    object.activity = @"Searching for LAN rooms…";
    object.rooms = [NSMutableArray array];
    object.lanBrowser = [NSNetServiceBrowser new];
    object.lanBrowser.delegate = object;
    transport = object;
    Log(@"LAN search started");
    [object.lanBrowser searchForServicesOfType:LanType inDomain:@"local."];
    netplay::RefreshLobby();
}

NSArray<NSString *> *Options(bool team)
{
    return team ? @[@"灵梦＆紫", @"魔理沙＆爱丽丝", @"咲夜＆蕾米莉亚", @"妖梦＆幽幽子"]
                : @[@"Easy", @"Normal", @"Hard", @"Lunatic"];
}

void ChooseOption(bool team)
{
    NSArray<NSString *> *choices = Options(team);
    UIAlertController *dialog = [UIAlertController alertControllerWithTitle:team ? @"Team" : @"Host difficulty"
        message:nil preferredStyle:UIAlertControllerStyleAlert];
    for (u8 index = 0; index < choices.count; ++index)
        [dialog addAction:[UIAlertAction actionWithTitle:choices[index] style:UIAlertActionStyleDefault
            handler:^(UIAlertAction *) {
                if (team) selectedTeam = index;
                else selectedDifficulty = index;
                [launcher.tableView reloadData];
            }]];
    [dialog addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
    [Presenter() presentViewController:dialog animated:YES completion:nil];
}
}

@implementation TH08LobbyTransport
- (instancetype)init
{
    self = [super init];
    if (self) _bridge = -1;
    return self;
}

- (void)dealloc
{
    if (_bridge >= 0) close(_bridge);
}

- (void)advertiser:(MCNearbyServiceAdvertiser *)advertiser didReceiveInvitationFromPeer:(MCPeerID *)peer
    withContext:(NSData *)context invitationHandler:(void (^)(BOOL, MCSession *))handler
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (transport != self || advertiser != self.advertiser || self.session.connectedPeers.count ||
            self.invitedPeer || (self.expectedPeer && ![peer isEqual:self.expectedPeer]))
        {
            handler(NO, nil);
            return;
        }
        Log(@"nearby invitation accepted");
        self.invitedPeer = peer;
        self.invitationStarted = Now();
        self.issue = nil;
        self.activity = @"Establishing Nearby link…";
        handler(YES, self.session);
    });
}

- (void)browser:(MCNearbyServiceBrowser *)browser foundPeer:(MCPeerID *)peer
    withDiscoveryInfo:(NSDictionary<NSString *, NSString *> *)info
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (transport != self || browser != self.nearbyBrowser || self.session.connectedPeers.count ||
            self.invitedPeer || (self.expectedPeer && ![peer isEqual:self.expectedPeer])) return;
        Log(@"nearby peer discovered");
        self.invitedPeer = peer;
        self.invitationStarted = Now();
        self.issue = nil;
        self.activity = @"Establishing Nearby link…";
        [browser invitePeer:peer toSession:self.session withContext:nil timeout:10];
    });
}

- (void)browser:(MCNearbyServiceBrowser *)browser lostPeer:(MCPeerID *)peer {}

- (void)advertiser:(MCNearbyServiceAdvertiser *)advertiser didNotStartAdvertisingPeer:(NSError *)error
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (transport != self || advertiser != self.advertiser) return;
        self.issue = error.localizedDescription;
        self.retryAt = Now() + 3;
        Log([NSString stringWithFormat:@"nearby advertising failed (%ld)", (long)error.code]);
        netplay::RefreshLobby();
    });
}

- (void)browser:(MCNearbyServiceBrowser *)browser didNotStartBrowsingForPeers:(NSError *)error
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (transport != self || browser != self.nearbyBrowser) return;
        self.issue = error.localizedDescription;
        self.retryAt = Now() + 3;
        Log([NSString stringWithFormat:@"nearby browsing failed (%ld)", (long)error.code]);
        netplay::RefreshLobby();
    });
}

- (void)session:(MCSession *)session peer:(MCPeerID *)peer didChangeState:(MCSessionState)state
{
    dispatch_async(dispatch_get_main_queue(), ^{
        if (transport != self || session != self.session || ![peer isEqual:self.invitedPeer]) return;
        Log([NSString stringWithFormat:@"nearby peer state=%ld", (long)state]);
        if (state == MCSessionStateConnected)
        {
            self.expectedPeer = peer;
            self.issue = self.activity = nil;
            self.retryAt = 0;
            [self.advertiser stopAdvertisingPeer];
            [self.nearbyBrowser stopBrowsingForPeers];
        }
        if (state == MCSessionStateNotConnected)
        {
            self.invitedPeer = nil;
            self.retryAt = Now() + 1;
            self.activity = @"Nearby link lost · retrying…";
        }
        netplay::RefreshLobby();
    });
}

- (void)session:(MCSession *)session didReceiveData:(NSData *)data fromPeer:(MCPeerID *)peer
{
    if (!data.length || data.length > 512) return;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (transport != self || session != self.session || self.bridge < 0 ||
            ![peer isEqual:self.invitedPeer]) return;
        sockaddr_in endpoint = {};
        endpoint.sin_family = AF_INET;
        endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        endpoint.sin_port = htons(self.gamePort);
        sendto(self.bridge, data.bytes, data.length, 0,
               reinterpret_cast<sockaddr *>(&endpoint), sizeof(endpoint));
    });
}

- (void)session:(MCSession *)session didReceiveStream:(NSInputStream *)stream
    withName:(NSString *)name fromPeer:(MCPeerID *)peer {}
- (void)session:(MCSession *)session didStartReceivingResourceWithName:(NSString *)name
    fromPeer:(MCPeerID *)peer withProgress:(NSProgress *)progress {}
- (void)session:(MCSession *)session didFinishReceivingResourceWithName:(NSString *)name
    fromPeer:(MCPeerID *)peer atURL:(NSURL *)url withError:(NSError *)error {}

- (void)netServiceBrowser:(NSNetServiceBrowser *)browser didFindService:(NSNetService *)service
    moreComing:(BOOL)moreComing
{
    if (self.rooms.count < 12) [self.rooms addObject:service];
    if (self == transport && !moreComing) [launcher.tableView reloadData];
}
- (void)netServiceBrowser:(NSNetServiceBrowser *)browser didRemoveService:(NSNetService *)service
    moreComing:(BOOL)moreComing
{
    [self.rooms removeObject:service];
    if (self == transport && !moreComing) [launcher.tableView reloadData];
}
- (void)netServiceBrowser:(NSNetServiceBrowser *)browser didNotSearch:(NSDictionary *)errors
{
    self.issue = @"无法搜索。请检查系统的本地网络权限。";
    self.activity = nil;
    Log([NSString stringWithFormat:@"LAN search failed (%@)", errors[NSNetServicesErrorCode]]);
    netplay::RefreshLobby();
}
- (void)netService:(NSNetService *)service didNotPublish:(NSDictionary *)errors
{
    self.issue = @"无法广播房间。对方仍可手填房主地址和端口。";
    Log([NSString stringWithFormat:@"LAN publish failed (%@)", errors[NSNetServicesErrorCode]]);
    netplay::RefreshLobby();
}
- (void)netServiceDidPublish:(NSNetService *)service { Log(@"LAN room published"); }

- (void)netService:(NSNetService *)service didNotResolve:(NSDictionary *)errors
{
    if (self != transport) return;
    self.activity = nil;
    self.issue = @"Could not resolve LAN room. Try Direct with the host address.";
    Log([NSString stringWithFormat:@"LAN resolve failed (%@)", errors[NSNetServicesErrorCode]]);
    netplay::RefreshLobby();
}
- (void)netServiceDidResolveAddress:(NSNetService *)service
{
    if (self != transport) return;
    for (NSData *data in service.addresses)
    {
        if (data.length < sizeof(sockaddr_in)) continue;
        const sockaddr_in *address = static_cast<const sockaddr_in *>(data.bytes);
        if (address->sin_family != AF_INET) continue;
        char host[INET_ADDRSTRLEN];
        if (inet_ntop(AF_INET, &address->sin_addr, host, sizeof(host)) &&
            netplay::Join(host, ntohs(address->sin_port), self.team, false, self.delay))
        {
            netplay::StopPlatformTransport();
            netplay::RefreshLobby();
            return;
        }
    }
    self.activity = nil;
    self.issue = @"Unable to join this IPv4 room. Try Direct with the host address.";
    Log(@"LAN resolve returned no usable endpoint");
    netplay::RefreshLobby();
}
@end

@implementation TH08OnlineLauncherController
{
    UISegmentedControl *_modeControl;
    UITextField *_directField;
    UITextField *_relayField;
    UITextField *_roomField;
    UIStepper *_delayStepper;
    UILabel *_statusLabel;
    UILabel *_peerLabel;
    UILabel *_delayLabel;
    __weak UITableViewCell *_startCell;
    bool _busy;
}

- (instancetype)init
{
    self = [super initWithStyle:UITableViewStyleInsetGrouped];
    if (self)
    {
        self.title = @"TH08 Online";
        self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc]
            initWithBarButtonSystemItem:UIBarButtonSystemItemDone target:self action:@selector(closePressed)];
    }
    return self;
}

- (UITextField *)endpointField:(NSString *)placeholder value:(NSString *)value keyboard:(UIKeyboardType)keyboard
{
    UITextField *field = [[UITextField alloc] initWithFrame:CGRectZero];
    field.text = value;
    field.placeholder = placeholder;
    field.keyboardType = keyboard;
    field.autocorrectionType = UITextAutocorrectionTypeNo;
    field.autocapitalizationType = UITextAutocapitalizationTypeNone;
    field.clearButtonMode = UITextFieldViewModeWhileEditing;
    field.textAlignment = NSTextAlignmentRight;
    field.accessibilityLabel = placeholder;
    [field addTarget:self action:@selector(saveFields) forControlEvents:UIControlEventEditingChanged];
    UIToolbar *toolbar = [[UIToolbar alloc] initWithFrame:CGRectZero];
    [toolbar sizeToFit];
    toolbar.items = @[[[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFlexibleSpace
                     target:nil action:nil], [[UIBarButtonItem alloc] initWithBarButtonSystemItem:
                     UIBarButtonSystemItemDone target:self action:@selector(doneEditing)]];
    field.inputAccessoryView = toolbar;
    return field;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    self.tableView.keyboardDismissMode = UIScrollViewKeyboardDismissModeInteractive;
    _modeControl = [[UISegmentedControl alloc] initWithItems:@[@"LAN", @"Direct", @"Relay", @"Nearby"]];
    _modeControl.selectedSegmentIndex = selectedMode;
    [_modeControl addTarget:self action:@selector(modeChanged) forControlEvents:UIControlEventValueChanged];
    _directField = [self endpointField:@"192.168.1.2:38008" value:directAddress keyboard:UIKeyboardTypeURL];
    _relayField = [self endpointField:@"server-ip:3478" value:relayAddress keyboard:UIKeyboardTypeURL];
    _roomField = [self endpointField:@"Room code" value:relayRoom keyboard:UIKeyboardTypeASCIICapable];
    _delayStepper = [[UIStepper alloc] initWithFrame:CGRectZero];
    _delayStepper.minimumValue = MULTI_NET_MIN_INPUT_DELAY;
    _delayStepper.maximumValue = 8;
    _delayStepper.value = selectedDelay;
    [_delayStepper addTarget:self action:@selector(delayChanged) forControlEvents:UIControlEventValueChanged];
    _statusLabel = [UILabel new];
    _peerLabel = [UILabel new];
    _delayLabel = [UILabel new];
    _statusLabel.numberOfLines = _peerLabel.numberOfLines = 0;
    _peerLabel.textColor = UIColor.secondaryLabelColor;
    _peerLabel.font = [UIFont preferredFontForTextStyle:UIFontTextStyleFootnote];
    [self refreshStatus];
}

- (void)saveFields
{
    directAddress = [_directField.text copy];
    relayAddress = [_relayField.text copy];
    relayRoom = [_roomField.text copy];
}

- (void)doneEditing { [self.view endEditing:YES]; }

- (void)modeChanged
{
    [self doneEditing];
    netplay::Disconnect();
    selectedMode = _modeControl.selectedSegmentIndex;
    [self.tableView reloadData];
    [self refreshStatus];
}

- (void)delayChanged
{
    selectedDelay = static_cast<u16>(_delayStepper.value);
    [self refreshStatus];
}

- (void)closePressed
{
    [self saveFields];
    netplay::Disconnect();
    netplay::DismissLobby();
}

- (void)presentationControllerDidDismiss:(UIPresentationController *)controller
{
    if (launcher == self)
    {
        launcher = nil;
        netplay::Disconnect();
    }
}

- (void)refreshStatus
{
    if (!self.isViewLoaded) return;
    const bool busy = netplay::IsInRoom() || transport.activity != nil;
    NSString *description = transport.issue ?: transport.activity ?: @(netplay::Status());
    if (netplay::IsInRoom() && transport.issue)
        description = [NSString stringWithFormat:@"%s\n%@", netplay::Status(), description];
    if (![_statusLabel.text isEqualToString:description]) _statusLabel.text = description;
    NSString *peer = netplay::IsConnected() ? @"Peer connected" : @"No peer connected";
    if (netplay::IsInRoom() && transport.hostAddress)
        peer = [NSString stringWithFormat:@"%@\n%@", peer, transport.hostAddress];
    if (![_peerLabel.text isEqualToString:peer]) _peerLabel.text = peer;
    const u16 delay = netplay::IsConnected() ? netplay::InputDelay() : selectedDelay;
    if (_delayStepper.value != delay) _delayStepper.value = delay;
    NSString *delayText = [NSString stringWithFormat:@"Input delay: %u frames", delay];
    if (![_delayLabel.text isEqualToString:delayText]) _delayLabel.text = delayText;
    _delayStepper.enabled = !busy;
    _startCell.userInteractionEnabled = netplay::CanStart();
    _startCell.contentView.alpha = netplay::CanStart() ? 1 : 0.4;
    if (_busy != busy)
    {
        _busy = busy;
        [self.tableView reloadData];
    }
}

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tableView { return 5; }

- (NSInteger)tableView:(UITableView *)tableView numberOfRowsInSection:(NSInteger)section
{
    if (section == 0) return 1;
    if (section == 1)
    {
        if (selectedMode == 1) return 1;
        if (selectedMode == 2) return 2;
        return selectedMode == 0 ? transport.rooms.count : 0;
    }
    if (section == 2) return 2;
    if (section == 3) return 3;
    return 4;
}

- (NSString *)tableView:(UITableView *)tableView titleForHeaderInSection:(NSInteger)section
{
    return @[@"Connection", @"Address", @"Session", @"Status", @"Game"][section];
}

- (UITableViewCell *)contentCell:(UIView *)content
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.selectionStyle = UITableViewCellSelectionStyleNone;
    content.translatesAutoresizingMaskIntoConstraints = NO;
    [cell.contentView addSubview:content];
    UILayoutGuide *guide = cell.contentView.layoutMarginsGuide;
    [NSLayoutConstraint activateConstraints:@[
        [content.leadingAnchor constraintEqualToAnchor:guide.leadingAnchor],
        [content.trailingAnchor constraintEqualToAnchor:guide.trailingAnchor],
        [content.topAnchor constraintEqualToAnchor:cell.contentView.topAnchor constant:8],
        [content.bottomAnchor constraintEqualToAnchor:cell.contentView.bottomAnchor constant:-8]
    ]];
    return cell;
}

- (UITableViewCell *)fieldCell:(UITextField *)field title:(NSString *)title
{
    UILabel *label = [UILabel new];
    label.text = title;
    [label setContentHuggingPriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisHorizontal];
    UIStackView *line = [[UIStackView alloc] initWithArrangedSubviews:@[label, field]];
    line.spacing = 12;
    [field.heightAnchor constraintGreaterThanOrEqualToConstant:28].active = YES;
    return [self contentCell:line];
}

- (UITableViewCell *)actionCell:(NSString *)title enabled:(BOOL)enabled destructive:(BOOL)destructive
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.textLabel.text = title;
    cell.textLabel.textAlignment = NSTextAlignmentCenter;
    cell.textLabel.textColor = destructive ? UIColor.systemRedColor : self.view.tintColor;
    cell.accessibilityTraits |= UIAccessibilityTraitButton;
    cell.userInteractionEnabled = enabled;
    cell.contentView.alpha = enabled ? 1 : 0.4;
    return cell;
}

- (UITableViewCell *)tableView:(UITableView *)tableView cellForRowAtIndexPath:(NSIndexPath *)indexPath
{
    const NSInteger row = indexPath.row;
    if (indexPath.section == 0) return [self contentCell:_modeControl];
    if (indexPath.section == 1)
    {
        if (selectedMode == 1) return [self fieldCell:_directField title:@"Host address"];
        if (selectedMode == 2) return row ? [self fieldCell:_roomField title:@"Room"] :
                                           [self fieldCell:_relayField title:@"Relay"];
        return [self actionCell:transport.rooms[row].name enabled:YES destructive:NO];
    }
    if (indexPath.section == 2)
        return [self actionCell:row ? @"Join Session" : @"Host Session" enabled:!netplay::IsInRoom() destructive:NO];
    if (indexPath.section == 3)
    {
        if (row == 0) return [self contentCell:_statusLabel];
        if (row == 1) return [self contentCell:_peerLabel];
        UIStackView *delayRow = [[UIStackView alloc] initWithArrangedSubviews:@[_delayLabel, _delayStepper]];
        delayRow.spacing = 12;
        delayRow.alignment = UIStackViewAlignmentCenter;
        return [self contentCell:delayRow];
    }
    if (row == 0) return [self actionCell:[@"Team · " stringByAppendingString:Options(true)[selectedTeam]]
        enabled:!_busy destructive:NO];
    if (row == 1) return [self actionCell:[@"Host difficulty · " stringByAppendingString:Options(false)[selectedDifficulty]]
        enabled:!_busy destructive:NO];
    if (row == 2)
    {
        UITableViewCell *cell = [self actionCell:@"Start Online Game" enabled:netplay::CanStart() destructive:NO];
        _startCell = cell;
        return cell;
    }
    return [self actionCell:@"Leave Session" enabled:_busy destructive:YES];
}

- (void)tableView:(UITableView *)tableView didSelectRowAtIndexPath:(NSIndexPath *)indexPath
{
    [tableView deselectRowAtIndexPath:indexPath animated:YES];
    [self doneEditing];
    [self saveFields];
    const NSInteger row = indexPath.row;
    if (indexPath.section == 1 && selectedMode == 0 && row < transport.rooms.count)
    {
        NSNetService *room = transport.rooms[row];
        [transport.lanBrowser stop];
        transport.resolving = room;
        transport.activity = @"Resolving LAN room…";
        room.delegate = transport;
        [room resolveWithTimeout:5];
        [self refreshStatus];
    }
    else if (indexPath.section == 2 && !netplay::IsInRoom())
    {
        if (selectedMode == 3) StartNearby(row == 0);
        else if (selectedMode == 0 && row == 1) BrowseLan();
        else StartAddress(row == 0, selectedMode == 2);
    }
    else if (indexPath.section == 4)
    {
        if (row == 0 && !_busy) ChooseOption(true);
        if (row == 1 && !_busy) ChooseOption(false);
        if (row == 2) netplay::RequestStart();
        if (row == 3) netplay::Disconnect();
    }
}
@end

namespace th08
{
namespace netplay
{
void StopPlatformTransport()
{
    TH08LobbyTransport *object = transport;
    transport = nil;
    if (!object) { RefreshLobby(); return; }
    [object.resolving stop];
    [object.lanBrowser stop];
    [object.publication stop];
    [object.advertiser stopAdvertisingPeer];
    [object.nearbyBrowser stopBrowsingForPeers];
    object.session.delegate = nil;
    [object.session disconnect];
    [launcher.tableView reloadData];
    RefreshLobby();
}

void PumpPlatformTransport()
{
    TH08LobbyTransport *object = transport;
    if (!object || object.bridge < 0) return;
    NSArray<MCPeerID *> *peers = object.session.connectedPeers;
    const NSTimeInterval now = Now();
    if (peers.count == 0)
    {
        if ((object.retryAt && now >= object.retryAt) ||
            (object.invitedPeer && now - object.invitationStarted > 12) ||
            (!object.nearbyHost && !object.invitedPeer && now - object.discoveryStarted > 15))
        {
            if (!object.expectedPeer)
                object.issue = @"No Nearby link yet. Enable Wi-Fi and Bluetooth on both devices; retrying…";
            StartNearbyDiscovery(object, true);
        }
    }
    for (unsigned packet = 0; packet < 64; ++packet)
    {
        unsigned char buffer[512];
        sockaddr_in source = {};
        socklen_t length = sizeof(source);
        const ssize_t bytes = recvfrom(object.bridge, buffer, sizeof(buffer), 0,
                                       reinterpret_cast<sockaddr *>(&source), &length);
        if (bytes <= 0) break;
        if (peers.count != 1 || ![peers.firstObject isEqual:object.invitedPeer] ||
            ntohs(source.sin_port) != object.gamePort) continue;
        MultiNetPacketType type;
        if (!GetMultiNetPacketType(buffer, static_cast<u32>(bytes), &type)) continue;
        // Handshake and explicit leave are important but rare; input bundles
        // already contain repeat samples and shouldn't build a reliable queue.
        const MCSessionSendDataMode mode = type == MULTI_NET_PACKET_INPUT ?
            MCSessionSendDataUnreliable : MCSessionSendDataReliable;
        NSError *sendError = nil;
        if (![object.session sendData:[NSData dataWithBytes:buffer length:bytes]
                                  toPeers:peers withMode:mode error:&sendError] &&
            now >= object.nextSendWarning)
        {
            object.nextSendWarning = now + 2;
            Log([NSString stringWithFormat:@"nearby send failed (%@ %ld)",
                 sendError.domain, (long)sendError.code]);
        }
    }
}

bool WaitingForNearbyLink()
{
    return transport && transport.bridge >= 0 && transport.session.connectedPeers.count == 0;
}

void ResumePlatformTransport()
{
    if (WaitingForNearbyLink())
    {
        transport.issue = nil;
        transport.retryAt = Now();
    }
}

void ShowLobby()
{
    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *presenter = Presenter();
        if (launcher || !presenter || [presenter isKindOfClass:UIAlertController.class]) return;
        TH08OnlineLauncherController *controller = [TH08OnlineLauncherController new];
        UINavigationController *navigation = [[UINavigationController alloc] initWithRootViewController:controller];
        navigation.modalPresentationStyle = UIModalPresentationPageSheet;
        navigation.presentationController.delegate = controller;
        launcher = controller;
        Log(@"opened TH07-style online settings");
        [presenter presentViewController:navigation animated:YES completion:nil];
    });
}

bool IsLobbyOpen() { return launcher != nil; }

void DismissLobby()
{
    TH08OnlineLauncherController *controller = launcher;
    launcher = nil;
    [controller.navigationController dismissViewControllerAnimated:YES completion:nil];
}

void RefreshLobby() { [launcher refreshStatus]; }

void ShowMatchError(const char *message)
{
    NSString *text = @(message);
    dispatch_async(dispatch_get_main_queue(), ^{ Present(@"Online Session Ended", text); });
}
}
}
