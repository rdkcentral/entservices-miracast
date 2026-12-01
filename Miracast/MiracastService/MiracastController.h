/*
 * If not stated otherwise in this file or this component's Licenses.txt file the
 * following copyright and licenses apply:
 *
 * Copyright 2023 RDK Management
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef _MIRACAST_CONTROLLER_H_
#define _MIRACAST_CONTROLLER_H_

#include <string>
#include <sstream>
#include <fcntl.h>
#include <algorithm>
#include <vector>
#include <glib.h>
#include <semaphore.h>
#include "libIBus.h"
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/epoll.h>
#include <fstream>
#include <ifaddrs.h>
#include <netdb.h>
#include <mutex>
#include <condition_variable>
#include <cstdint>
#include <MiracastCommon.h>
#include "MiracastP2P.h"
#include "MiracastLogger.h"
#include <interfaces/IMiracastService.h>

using namespace std;
using namespace MIRACAST;
using namespace WPEFramework;
using MiracastServiceReasonCode = WPEFramework::Exchange::IMiracastService::ReasonCode;
using MiracastPlayerState = WPEFramework::Exchange::IMiracastService::PlayerState;

#define THUNDER_REQ_THREAD_CLIENT_CONNECTION_WAITTIME (30)
#define MAX_IFACE_NAME_LEN 16

/**
 * Abstract class for MiracastService Notification.
 */
class MiracastServiceNotifier
{
public:
    virtual void onMiracastServiceClientConnectionRequest(string client_mac, string client_name) = 0;
    virtual void onMiracastServiceClientConnectionError(string client_mac, string client_name , MiracastServiceReasonCode reason_code ) = 0;
    virtual void onMiracastServiceLaunchRequest(string src_dev_ip, string src_dev_mac, string src_dev_name, string sink_dev_ip, bool is_connect_req_reported ) = 0;
    virtual void onStateChange(eMIRA_SERVICE_STATES state ) = 0;
};

class MiracastController
{
public:
    static MiracastController *getInstance( MiracastError &error_code , MiracastServiceNotifier *notifier = nullptr, std::string p2p_ctrl_iface = "");
    static void destroyInstance();

    void event_handler(P2P_EVENTS eventId, void *data, size_t len );

    MiracastError discover_devices(bool isNotificationRequired = true);
    MiracastError connect_device(std::string device_mac , std::string device_name );
    MiracastError cancel_negotiation(void);

    std::string get_localIp();
    std::string get_wfd_streaming_port_number();
    std::string get_connected_device_mac();
    std::vector<DeviceInfo *> get_allPeers();

    bool get_connection_status();
    DeviceInfo *get_device_details(const std::string& mac);

    void send_thundermsg_to_controller_thread(CONTROLLER_MSGQ_STRUCT controller_msgq_data);

    void Controller_Thread(void *args);
    void notify_ConnectionRequest(std::string device_name,std::string device_mac);

    MiracastError stop_discover_devices(bool isNotificationRequired = true);
    MiracastError set_WFDParameters(void);
    void restart_session_discovery(const std::string& mac_address);
    void flush_current_session(void);
    void remove_P2PGroupInstance(void);
    void restart_session(bool start_discovering_enabled);
    void stop_session(bool remove_p2p_group_async = false);
    std::string get_device_name(const std::string& mac);
    MiracastError set_FriendlyName(std::string friendly_name , bool apply = false);
    std::string get_FriendlyName(void);
    void set_enable(bool is_enabled);
    void accept_client_connection(const std::string& is_accepted);

    void set_WFDSourceMACAddress(std::string MAC_Addr);
    void set_WFDSourceName(std::string device_name);
    std::string get_WFDSourceName(void);
    std::string get_WFDSourceMACAddress(void);
    void reset_WFDSourceMACAddress(void);
    void reset_WFDSourceName(void);

    void set_NewSourceMACAddress(std::string MAC_Addr);
    void set_NewSourceName(std::string device_name);
    std::string get_NewSourceName(void);
    std::string get_NewSourceMACAddress(void);
    void reset_NewSourceMACAddress(void);
    void reset_NewSourceName(void);

    void setP2PBackendDiscovery(bool is_enabled);
    void switch_launch_request_context(const std::string& source_dev_ip,const std::string& source_dev_mac,const std::string& source_dev_name,const std::string& sink_dev_ip);
    void start_discoveryAsync(void);
    void stop_discoveryAsync(void);
    void restart_discoveryAsync(void);
    /* Posts a stop-discovery request and waits until the controller thread has torn down the P2P session. */
    bool stop_discoveryAndWait(uint32_t timeout_ms);

private:
    static MiracastController *m_miracast_ctrl_obj;
    MiracastController();
    virtual ~MiracastController();
    MiracastController &operator=(const MiracastController &) = delete;
    MiracastController(const MiracastController &) = delete;

    std::string parse_p2p_event_data(const char *tmpBuff, const char *lookup_data );
    std::string start_DHCPClient(const std::string& interface, std::string &default_gw_ip_addr);
    MiracastError initiate_TCP(std::string go_ip);
    MiracastError connect_Sink();
    MiracastError create_ControllerFramework(std::string p2p_ctrl_iface);
    MiracastError destroy_ControllerFramework(void);
    void checkAndInitiateP2PBackendDiscovery(void);
    std::string getifNameByIPv4(const std::string& ip_address);
    bool getConnectionStatusByARPING( const char* remote_address, const char* interface );
    void remove_ARPEntry(std::string& ipAddress);
    void create_DeviceCacheData(std::string deviceMAC,std::string authType,std::string modelName,std::string deviceType, bool force_overwrite);
    void set_localIp(std::string ipAddr);
    void set_SourcePeerIface(std::string& devMac, const std::string& peer_iface_mac);
    std::string get_SourcePeerIface(std::string& devMac);

    MiracastServiceNotifier *m_notify_handler;
    std::string m_connected_mac_addr;
    std::string m_connected_device_name;
    std::string m_new_device_mac_addr;
    std::string m_new_device_name;
    std::string m_localIp;
    vector<DeviceInfo *> m_deviceInfoList;
    GroupInfo *m_groupInfo;
    bool m_connectionStatus;
    bool m_p2p_backend_discovery{false};
    bool m_start_discovering_enabled{false};
    bool m_connect_req_notified{false};
    std::string  m_current_device_name;
    std::string  m_current_device_mac_addr;

    /*members for interacting with wpa_supplicant*/
    MiracastP2P *m_p2p_ctrl_obj;

    MiracastThread *m_controller_thread;
    int m_tcpserverSockfd;

    std::mutex m_stop_discovery_mutex;
    std::condition_variable m_stop_discovery_cv;
    uint64_t m_stop_discovery_posted{0};
    uint64_t m_stop_discovery_processed{0};
    eCONTROLLER_FW_STATES convertP2PtoSessionActions(P2P_EVENTS eventId);
    std::string start_DHCPServer(const std::string& interface);
};

#endif
