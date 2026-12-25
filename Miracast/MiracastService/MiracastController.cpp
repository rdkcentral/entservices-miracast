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

#include "MiracastController.h"

void ControllerThreadCallback(void *args);

bool appendDhcpOutput(char* destination, const size_t capacity, const char* line)
{
    if (destination == nullptr || line == nullptr || capacity == 0)
        return false;
    const size_t used = strnlen(destination, capacity);
    if (used >= capacity)
        return false;
    const int written = snprintf(destination + used, capacity - used, "%s", line);
    return written >= 0 && static_cast<size_t>(written) < capacity - used;
}

MiracastController *MiracastController::m_miracast_ctrl_obj{nullptr};

MiracastController *MiracastController::getInstance(MiracastError &error_code, MiracastServiceNotifier *notifier, std::string p2p_ctrl_iface)
{
    MIRACASTLOG_TRACE("Entering...");
    if (nullptr == m_miracast_ctrl_obj)
    {
        m_miracast_ctrl_obj = new MiracastController();
        if (nullptr != m_miracast_ctrl_obj)
        {
            m_miracast_ctrl_obj->m_notify_handler = notifier;
            error_code = m_miracast_ctrl_obj->create_ControllerFramework(std::move(p2p_ctrl_iface));
            if ( MIRACAST_OK != error_code )
            {
                delete m_miracast_ctrl_obj;
                m_miracast_ctrl_obj = nullptr;
            }
        }
    }
    MIRACASTLOG_TRACE("Exiting...");
    return m_miracast_ctrl_obj;
}

void MiracastController::destroyInstance()
{
    MIRACASTLOG_TRACE("Entering...");
    if (nullptr != m_miracast_ctrl_obj)
    {
        m_miracast_ctrl_obj->destroy_ControllerFramework();
        delete m_miracast_ctrl_obj;
        m_miracast_ctrl_obj = nullptr;
    }
    MIRACASTLOG_TRACE("Exiting...");
}

MiracastController::MiracastController(void)
{
    MIRACASTLOG_TRACE("Entering...");

    m_notify_handler = nullptr;
    m_groupInfo = nullptr;
    m_p2p_ctrl_obj = nullptr;
    m_controller_thread = nullptr;
    m_tcpserverSockfd = -1;
    m_connectionStatus = false;
    setP2PBackendDiscovery(false);

    MIRACASTLOG_TRACE("Exiting...");
}

MiracastController::~MiracastController()
{
    MIRACASTLOG_TRACE("Entering...");

    while (!m_deviceInfoList.empty())
    {
        delete m_deviceInfoList.back();
        m_deviceInfoList.pop_back();
    }

    if (nullptr != m_groupInfo)
    {
        delete m_groupInfo;
        m_groupInfo = nullptr;
    }

    MIRACASTLOG_TRACE("Exiting...");
}

MiracastError MiracastController::create_ControllerFramework(std::string p2p_ctrl_iface)
{
    MiracastError ret_code = MIRACAST_OK;
    MIRACASTLOG_TRACE("Entering...");

    m_controller_thread = new MiracastThread(CONTROLLER_THREAD_NAME,
                                             CONTROLLER_THREAD_STACK,
                                             CONTROLLER_MSGQ_COUNT,
                                             CONTROLLER_MSGQ_SIZE,
                                             reinterpret_cast<void (*)(void *)>(&ControllerThreadCallback),
                                             this);
    if ((nullptr == m_controller_thread)||
        ( MIRACAST_OK != m_controller_thread->start()))
    {
        ret_code = MIRACAST_CONTROLLER_INIT_FAILED;
    }
    else{
        m_p2p_ctrl_obj = MiracastP2P::getInstance(ret_code,std::move(p2p_ctrl_iface));
    }
    if ( MIRACAST_OK != ret_code ){
        destroy_ControllerFramework();
    }
    MIRACASTLOG_TRACE("Exiting...");
    return ret_code;
}

MiracastError MiracastController::destroy_ControllerFramework(void)
{
    MIRACASTLOG_TRACE("Entering...");

    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    MIRACASTLOG_INFO("[MIRACAST_SERVICE_SHUTDOWN]");
    controller_msgq_data.state = CONTROLLER_SELF_ABORT;
    send_thundermsg_to_controller_thread(controller_msgq_data);

    if (nullptr != m_p2p_ctrl_obj)
    {
        MiracastP2P::destroyInstance();
        m_p2p_ctrl_obj = nullptr;
    }
    if (nullptr != m_controller_thread){
        delete m_controller_thread;
        m_controller_thread = nullptr;
    }
    MIRACASTLOG_TRACE("Exiting...");
    return MIRACAST_OK;
}

std::string MiracastController::parse_p2p_event_data(const char *tmpBuff, const char *lookup_data)
{
    char return_buf[1024] = {0};
    const char  *ret = nullptr, 
                *ret_equal = nullptr,
                *ret_space = nullptr,
                *quote_start = nullptr,
                *quote_end = nullptr;
    ret = strstr(tmpBuff, lookup_data);

    if (nullptr != ret)
    {
        if (0 == strncmp(ret, lookup_data, strlen(lookup_data)))
        {
            ret_equal = strstr(ret, "=");
            if (!ret_equal)
            {
                MIRACASTLOG_ERROR("Failed to find '=' in parsed data");
                return "";
            }
            
            ret_space = strstr(ret_equal, " ");

            if (0 == strncmp("name", lookup_data, strlen(lookup_data)))
            {
                quote_start = strstr(ret_equal, "'");
                if (quote_start) {
                    quote_end = strstr(quote_start + 1, "'");
                }
            }

            if (0 == strncmp("ssid", lookup_data, strlen(lookup_data)))
            {
                quote_start = strstr(ret_equal, "\"");
                if (quote_start) {
                    quote_end = strstr(quote_start + 1, "\"");
                }
            }

            if (quote_start && quote_end) {
                unsigned int length = quote_end - quote_start;
                if (length < sizeof(return_buf)) {
                   snprintf(return_buf, length, "%s", quote_start + 1);
                }
            }
            else if (ret_space)
            {
                snprintf(return_buf, (int)(ret_space - ret_equal), "%s", ret + strlen(lookup_data) + 1);
                MIRACASTLOG_VERBOSE("Parsed Data is - %s", return_buf);
            }
            else
            {
                snprintf(return_buf, strlen(ret_equal - 1), "%s", ret + strlen(lookup_data) + 1);
                MIRACASTLOG_VERBOSE("Parsed Data is - %s", return_buf);
            }
        }
    }
    return std::string(return_buf);
}

std::string MiracastController::getifNameByIPv4(const std::string& ip_address)
{
    struct ifaddrs *ifaddrList = nullptr, *currentifa = nullptr;
    int family, s;
    char host[MAX_IFACE_NAME_LEN];
    std::string ifaceName = "";

    // Get list of all network interfaces
    if ( -1 == getifaddrs(&ifaddrList))
    {
        MIRACASTLOG_ERROR("getifaddrs failed[%s]",strerror(errno));
    }
    else
    {
        // Iterate through the list of network interfaces
        for ( currentifa = ifaddrList; nullptr != currentifa; currentifa = currentifa->ifa_next)
        {
            if ( nullptr == currentifa->ifa_addr )
            {
                continue;
            }
            family = currentifa->ifa_addr->sa_family;
            // Check for IPv4 address
            if ( AF_INET == family )
            {
                s = getnameinfo(currentifa->ifa_addr, sizeof(struct sockaddr_in), host, MAX_IFACE_NAME_LEN, NULL, 0, NI_NUMERICHOST);
                if (s != 0)
                {
                    MIRACASTLOG_ERROR("getnameinfo failed[%s]",strerror(errno));
                    break;
                }
                // Compare IP address with the given IP
                if ( 0 == strcmp(host, ip_address.c_str()))
                {
                    ifaceName = currentifa->ifa_name;
                }
            }
        }
        if ( nullptr != ifaddrList )
        {
            freeifaddrs(ifaddrList);
            ifaddrList = nullptr;
        }
    }
    return ifaceName;
}

std::string MiracastController::start_DHCPClient(const std::string& interface, std::string &default_gw_ip_addr)
{
    MIRACASTLOG_TRACE("Entering...");
    char data[1024] = {0};
    char command[128] = {0};
    char sys_cls_file_ifidx[128] = {0};
    std::string local_addr = "",
                gw_ip_addr = "",
                popen_buffer = "",
                system_cmd_buffer = "";
    std::smatch match;
    std::regex localipRegex(R"(lease\s+of\s+(\d+\.\d+\.\d+\.\d+)\s+obtained)");
    std::regex goipRegex1(R"(default\s+gw\s+(\d+\.\d+\.\d+\.\d+)\s+dev)");
    std::regex goipRegex2(R"(Adding\s+DNS\s+(\d+\.\d+\.\d+\.\d+))", std::regex_constants::icase);
    FILE *popen_file_ptr = nullptr;
    char *current_line_buffer = nullptr;
    std::size_t len = 0;
    unsigned char retry_count = 5;

    snprintf( sys_cls_file_ifidx , sizeof(sys_cls_file_ifidx), "/sys/class/net/%s/ifindex" , interface.c_str());

    std::ifstream ifIndexFile(sys_cls_file_ifidx);

    if (!ifIndexFile.good()) {
        MIRACASTLOG_ERROR("Could not find [%s]\n",sys_cls_file_ifidx);
        return std::string("");
    }

    snprintf(command, sizeof(command), "/sbin/udhcpc -v -i %s -s /etc/wifi_p2p/udhcpc.script 2>&1", interface.c_str());
    MIRACASTLOG_VERBOSE("command : [%s]", command);

    while ( retry_count-- )
    {
        popen_file_ptr = popen(command, "r");
        if (!popen_file_ptr)
        {
            MIRACASTLOG_ERROR("Could not open pipe for output.");
        }
        else
        {
            MIRACASTLOG_VERBOSE("udhcpc output as below:\n");
            memset( data , 0x00 , sizeof(data));
            while (getline(&current_line_buffer, &len, popen_file_ptr) != -1)
            {
                // Keep the bounded `data` buffer only for logging the running output;
                // regex matching must happen against the freshly-read line itself so a
                // lease/gateway line that arrives after `data` fills up (1023 bytes) is
                // never silently dropped from consideration.
                appendDhcpOutput(data, sizeof(data), current_line_buffer);
                popen_buffer = current_line_buffer;
                REMOVE_R(popen_buffer);
                REMOVE_N(popen_buffer);
                MIRACASTLOG_INFO("udhcpc line[%s] accumulatedOutput[%s]", popen_buffer.c_str(), data);

                if ( local_addr.empty() && (std::regex_search(popen_buffer, match, localipRegex)))
                {
                    local_addr = match[1];
                    MIRACASTLOG_INFO("local IP addr obtained is %s\n", local_addr.c_str());
                }

                /* Here retrieved the default gw ip address. Later it can be used as GO IP address if P2P-GROUP started as PERSISTENT */
                if ( gw_ip_addr.empty() && (std::regex_search(popen_buffer, match, goipRegex1)))
                {
                    gw_ip_addr = match[1];
                    MIRACASTLOG_INFO("GO IP addr obtained is %s\n", gw_ip_addr.c_str());
                }
                else if ( gw_ip_addr.empty() && (std::regex_search(popen_buffer, match, goipRegex2)))
                {
                    gw_ip_addr = match[1];
                    MIRACASTLOG_INFO("GO IP addr obtained is %s\n", gw_ip_addr.c_str());
                }
            }
            MIRACASTLOG_VERBOSE("udhcpc output done\n");
            pclose(popen_file_ptr);

            free(current_line_buffer);
            current_line_buffer = nullptr;

            if (!local_addr.empty()){
                MIRACASTLOG_INFO("%s is success\n", command);
                default_gw_ip_addr = std::move(gw_ip_addr);
                break;
            }
        }
    }
    MIRACASTLOG_TRACE("Exiting...");
    return local_addr;
}

std::string MiracastController::start_DHCPServer(const std::string& interface)
{
    MIRACASTLOG_TRACE("Entering...");
    std::string command = "";

    command = "ifconfig ";
    command.append(interface.c_str());
    command.append(" 192.168.59.1 netmask 255.255.255.0 up");
    MIRACASTLOG_INFO("command : [%s]", command.c_str());
    MiracastCommon::execute_SystemCommand(command.c_str());

    command = "/usr/bin/dnsmasq -p0 -i ";
    command.append(interface.c_str());
    command.append(" -F 192.168.59.50,192.168.59.230,255.255.255.0,24h --log-queries=extra");
    MIRACASTLOG_INFO("command : [%s]", command.c_str());
    MiracastCommon::execute_SystemCommand(command.c_str());

    MIRACASTLOG_TRACE("Exiting...");

    return "192.168.59.1";
}

eCONTROLLER_FW_STATES MiracastController::convertP2PtoSessionActions(P2P_EVENTS eventId)
{
    eCONTROLLER_FW_STATES state = CONTROLLER_INVALID_STATE;

    switch (eventId)
    {
    case EVENT_FOUND:
    {
        state = CONTROLLER_GO_DEVICE_FOUND;
    }
    break;
    case EVENT_PROVISION:
    case EVENT_SHOW_PIN:
    {
        state = CONTROLLER_GO_DEVICE_PROVISION;
    }
    break;
    case EVENT_STOP:
    {
        state = CONTROLLER_GO_STOP_FIND;
    }
    break;
    case EVENT_GO_NEG_REQ:
    {
        state = CONTROLLER_GO_NEG_REQUEST;
    }
    break;
    case EVENT_GO_NEG_SUCCESS:
    {
        state = CONTROLLER_GO_NEG_SUCCESS;
    }
    break;
    case EVENT_GO_NEG_FAILURE:
    {
        state = CONTROLLER_GO_NEG_FAILURE;
    }
    break;
    case EVENT_GROUP_STARTED:
    {
        state = CONTROLLER_GO_GROUP_STARTED;
    }
    break;
    case EVENT_FORMATION_SUCCESS:
    {
        state = CONTROLLER_GO_GROUP_FORMATION_SUCCESS;
    }
    break;
    case EVENT_FORMATION_FAILURE:
    {
        state = CONTROLLER_GO_GROUP_FORMATION_FAILURE;
    }
    break;
    case EVENT_DEVICE_LOST:
    {
        state = CONTROLLER_GO_DEVICE_LOST;
    }
    break;
    case EVENT_GROUP_REMOVED:
    {
        state = CONTROLLER_GO_GROUP_REMOVED;
    }
    break;
    case EVENT_ERROR:
    {
        state = CONTROLLER_GO_EVENT_ERROR;
    }
    break;
    default:
    {
        state = CONTROLLER_GO_UNKNOWN_EVENT;
    }
    break;
    }
    return state;
}

void MiracastController::restart_session(bool start_discovering_enabled)
{
    MIRACASTLOG_TRACE("Entering...");

    if (nullptr == m_groupInfo)
    {
        cancel_negotiation();
    }

    reset_WFDSourceMACAddress();
    reset_WFDSourceName();
    stop_session(false);
    if (start_discovering_enabled){
        discover_devices();
    }
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::stop_session(bool remove_p2p_group_async)
{
    MIRACASTLOG_TRACE("Entering...");
    stop_discover_devices();

    if (remove_p2p_group_async) {
        flush_current_session();
    } else {
        remove_P2PGroupInstance();
    }
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::remove_P2PGroupInstance(void)
{
    MIRACASTLOG_TRACE("Entering...");
    if (m_groupInfo)
    {
        char commandBuffer[200] = {0};

        if (( true == m_groupInfo->isGO )&&(nullptr != m_p2p_ctrl_obj))
        {
            m_p2p_ctrl_obj->remove_GroupInterface( m_groupInfo->interface );
        }
        if ( true == m_groupInfo->isGO )
        {
            strncpy( commandBuffer , "ps -ax | awk '/dnsmasq -p0 -i/ && !/grep/ {print $1}' | xargs kill -9" , sizeof(commandBuffer));
            commandBuffer[sizeof(commandBuffer) - 1] = '\0';
            MIRACASTLOG_INFO("Terminate old dnsmasq instance: [%s]",commandBuffer);
            MiracastCommon::execute_SystemCommand(commandBuffer);
            memset( commandBuffer , 0x00 , sizeof(commandBuffer));
            if (!m_groupInfo->srcDevIPAddr.empty())
            {
                remove_ARPEntry(m_groupInfo->srcDevIPAddr);
            }
        }
        else
        {
            strncpy( commandBuffer , "ps -ax | awk '/wifi_p2p\\/udhcpc/ && !/grep/ {print $1}' | xargs kill -9" , sizeof(commandBuffer));
            commandBuffer[sizeof(commandBuffer) - 1] = '\0';
            MIRACASTLOG_INFO("Terminate old udhcpc p2p instance : [%s]", commandBuffer);
            MiracastCommon::execute_SystemCommand(commandBuffer);
        }
        delete m_groupInfo;
        m_groupInfo = nullptr;
    }
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::checkAndInitiateP2PBackendDiscovery(void)
{
    if ( m_p2p_backend_discovery )
    {
        MIRACASTLOG_INFO("!!! BACKEND P2P DISCOVERY HAS BEEN STARTED !!!");
        /* Enabled the Device Discovery to allow other device to cast */
        discover_devices(false);
    }
    else
    {
        MIRACASTLOG_INFO("!!! BACKEND P2P DISCOVERY HAS DISABLED !!!");
        stop_discover_devices(false);
    }
}

void MiracastController::event_handler(P2P_EVENTS eventId, void *data, size_t len )
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    std::string event_buffer;
    MIRACASTLOG_TRACE("Entering...");

    event_buffer = (char *)data;
    free(data);

    if ( false == m_start_discovering_enabled )
    {
        MIRACASTLOG_INFO("Miracast discovery not enabled. So no need to notify to MiracastController");
        MIRACASTLOG_TRACE("Exiting...");
        return;
    }

    if (nullptr != m_controller_thread){
        controller_msgq_data.msg_type = P2P_MSG;
        controller_msgq_data.state = convertP2PtoSessionActions(eventId);
        strncpy(controller_msgq_data.msg_buffer, event_buffer.c_str(), sizeof(controller_msgq_data.msg_buffer));
        controller_msgq_data.msg_buffer[sizeof(controller_msgq_data.msg_buffer) - 1] = '\0';

        MIRACASTLOG_INFO("event_handler to Controller Action[%#08X] buffer:%s  ", controller_msgq_data.state, event_buffer.c_str());
        m_controller_thread->send_message(&controller_msgq_data, sizeof(controller_msgq_data));
        MIRACASTLOG_VERBOSE("event received : %d buffer:%s  ", eventId, event_buffer.c_str());
    }
    MIRACASTLOG_TRACE("Exiting...");
}

MiracastError MiracastController::set_WFDParameters(void)
{
    MIRACASTLOG_TRACE("Entering...");
    MiracastError ret = MIRACAST_FAIL;
    if (nullptr != m_p2p_ctrl_obj)
    {
        std::string ifName = getifNameByIPv4("192.168.59.1");
        m_p2p_ctrl_obj->remove_GroupInterface(std::move(ifName));
        ret = m_p2p_ctrl_obj->set_WFDParameters();
    }
    MIRACASTLOG_TRACE("Exiting...");
    return ret;
}

MiracastError MiracastController::discover_devices(bool isNotificationRequired)
{
    MIRACASTLOG_TRACE("Entering...");
    MiracastError ret = MIRACAST_FAIL;
    if (nullptr != m_p2p_ctrl_obj){
        ret = m_p2p_ctrl_obj->discover_devices();
        if ((nullptr != m_notify_handler) && (isNotificationRequired))
        {
            m_notify_handler->onStateChange(MIRACAST_SERVICE_STATE_DISCOVERABLE);
        }
    }
    MIRACASTLOG_TRACE("Exiting...");
    return ret;
}

MiracastError MiracastController::stop_discover_devices(bool isNotificationRequired)
{
    MIRACASTLOG_TRACE("Entering...");
    MiracastError ret = MIRACAST_FAIL;
    if (nullptr != m_p2p_ctrl_obj){
        ret = m_p2p_ctrl_obj->stop_discover_devices();
        if ((nullptr != m_notify_handler) && (isNotificationRequired))
        {
            m_notify_handler->onStateChange(MIRACAST_SERVICE_STATE_IDLE);
        }
    }
    MIRACASTLOG_TRACE("Exiting...");
    return ret;
}

MiracastError MiracastController::connect_device(std::string device_mac , std::string device_name )
{
    MIRACASTLOG_TRACE("Entering...");
    MIRACASTLOG_INFO("Connecting to the MAC - %s", device_mac.c_str());
    MiracastError ret = MIRACAST_FAIL;
    DeviceInfo *device_info_ptr = MiracastController::get_device_details(device_mac);

    if ((nullptr != m_p2p_ctrl_obj) && ( nullptr != device_info_ptr ))
    {
        ret = m_p2p_ctrl_obj->connect_device(device_mac,device_info_ptr->authType);
        if (MIRACAST_OK == ret )
        {
            set_WFDSourceMACAddress(device_mac);
            set_WFDSourceName(device_name);
            MIRACASTLOG_INFO("#### MCAST-TRIAGE-OK P2P-CONNECT SUCESS for Device[%s - %s] ####",device_name.c_str(),device_mac.c_str());
        }
        else
        {
            MIRACASTLOG_ERROR("#### MCAST-TRIAGE-NOK P2P CONNECT FAILURE FOR DEVICE[%s - %s] ####",device_name.c_str(),device_mac.c_str());
            if ( nullptr != m_notify_handler )
            {
                m_notify_handler->onMiracastServiceClientConnectionError( std::move(device_mac) , std::move(device_name) , WPEFramework::Exchange::IMiracastService::REASON_CODE_P2P_CONNECT_FAILURE );
            }
        }
    }
    MIRACASTLOG_TRACE("Exiting...");
    return ret;
}

MiracastError MiracastController::cancel_negotiation(void)
{
    MIRACASTLOG_TRACE("Entering...");
    MiracastError ret = MIRACAST_FAIL;
    if (nullptr != m_p2p_ctrl_obj){
        ret = m_p2p_ctrl_obj->cancel_negotiation();
    }
    MIRACASTLOG_TRACE("Exiting...");
    return ret;
}

std::string MiracastController::get_localIp()
{
    MIRACASTLOG_TRACE("Entering...");
    std::string ip_addr = "";
    if (nullptr != m_groupInfo)
    {
        ip_addr = m_groupInfo->localIPAddr;
    }
    MIRACASTLOG_TRACE("Exiting...");
    return ip_addr;
}

std::string MiracastController::get_connected_device_mac()
{
    std::string mac_address = "";
    mac_address = get_WFDSourceMACAddress();
    return mac_address;
}

std::vector<DeviceInfo *> MiracastController::get_allPeers()
{
    return m_deviceInfoList;
}

bool MiracastController::get_connection_status()
{
    return m_connectionStatus;
}

void MiracastController::create_DeviceCacheData(std::string deviceMAC,std::string authType,std::string modelName,std::string deviceType, bool force_overwrite)
{
    bool new_device_entry = false;
    MIRACASTLOG_TRACE("Entering...");
    DeviceInfo *cur_device_info_ptr = MiracastController::get_device_details(deviceMAC);

    // Allocate memory and update the device cache info
    if ( nullptr == cur_device_info_ptr )
    {
        cur_device_info_ptr = new DeviceInfo;
        new_device_entry = true;
        force_overwrite = true;
        MIRACASTLOG_VERBOSE("#### Creating Device Cache ####");
    }

    if (( nullptr != cur_device_info_ptr ) && (force_overwrite))
    {
        cur_device_info_ptr->deviceMAC = std::move(deviceMAC);
        cur_device_info_ptr->authType = std::move(authType);
        cur_device_info_ptr->modelName = std::move(modelName);
        cur_device_info_ptr->deviceType = std::move(deviceType);
        MIRACASTLOG_INFO("#### Device Cache Name[%s]Mac[%s]Authtype[%s]Type[%s] New[%u] Force[%u] ####",
                            cur_device_info_ptr->modelName.c_str(),
                            cur_device_info_ptr->deviceMAC.c_str(),
                            cur_device_info_ptr->authType.c_str(),
                            cur_device_info_ptr->deviceType.c_str(),
                            new_device_entry,
                            force_overwrite);
    }

    if ( new_device_entry && cur_device_info_ptr )
    {
        m_deviceInfoList.push_back(cur_device_info_ptr);
    }
    MIRACASTLOG_TRACE("Exiting...");
}

DeviceInfo *MiracastController::get_device_details(const std::string& MAC)
{
    DeviceInfo *deviceInfo = nullptr;
    std::size_t found;
    MIRACASTLOG_TRACE("Entering...");
    for (auto device : m_deviceInfoList)
    {
        found = device->deviceMAC.find(MAC);
        if (found != std::string::npos)
        {
            deviceInfo = device;
            break;
        }
    }
    MIRACASTLOG_TRACE("Exiting...");
    return deviceInfo;
}

std::string MiracastController::get_device_name(const std::string& mac_address)
{
    MIRACASTLOG_TRACE("Entering...");
    size_t found;
    std::string device_name = "";
    int i = 0;
    for (auto devices : m_deviceInfoList)
    {
        found = devices->deviceMAC.find(mac_address);
        if (found != std::string::npos)
        {
            device_name = devices->modelName;
            break;
        }
        i++;
    }
    MIRACASTLOG_TRACE("Exiting...");
    return device_name;
}

MiracastError MiracastController::set_FriendlyName(std::string friendly_name , bool apply )
{
    MiracastError ret = MIRACAST_OK;
    MIRACASTLOG_TRACE("Entering..");
    if (nullptr != m_p2p_ctrl_obj){
        ret = m_p2p_ctrl_obj->set_FriendlyName(std::move(friendly_name), apply );
    }
    MIRACASTLOG_TRACE("Exiting..");
    return ret;
}

std::string MiracastController::get_FriendlyName(void)
{
    std::string friendly_name = "";
    MIRACASTLOG_TRACE("Entering and Exiting...");

    if (nullptr != m_p2p_ctrl_obj){
        friendly_name = m_p2p_ctrl_obj->get_FriendlyName();
    }
    return friendly_name;
}

void MiracastController::remove_ARPEntry(std::string& ipAddress)
{
    char arpEntryRemoval[128] = {0},
         arpEntryCheck[128] = {0};
    unsigned int retry_count = 5;
    std::string popen_buffer = "";

    MIRACASTLOG_TRACE("Entering..");
    snprintf(arpEntryRemoval,sizeof(arpEntryRemoval),"arp -d %s",ipAddress.c_str());
    snprintf(arpEntryCheck,sizeof(arpEntryCheck),"awk '$1 == \"%s\" {print $1}' /proc/net/arp",ipAddress.c_str());
    while(retry_count--)
    {
        MIRACASTLOG_INFO("Remove ARP entry: [%s]",arpEntryRemoval);
        MiracastCommon::execute_SystemCommand(arpEntryRemoval);
        MIRACASTLOG_INFO("Check ARP entry: [%s]",arpEntryCheck);
        if ( true == MiracastCommon::execute_PopenCommand( arpEntryCheck , ipAddress.c_str() , 1 , popen_buffer , 500 ))
        {
            MIRACASTLOG_INFO("Still ARP entry there");
        }
        else
        {
            MIRACASTLOG_INFO("ARP entry removed sucessfully");
            break;
        }
    }
    MIRACASTLOG_TRACE("Exiting..");
}

bool MiracastController::getConnectionStatusByARPING( const char* remote_address, const char* interface )
{
    char commandBuffer[128] = {0};
    std::string popen_buffer = "";
    bool returnValue = false;
    MIRACASTLOG_TRACE("Entering...");
    snprintf( commandBuffer , sizeof(commandBuffer),"arping -c 1 %s -I %s" , remote_address, interface);
    returnValue = MiracastCommon::execute_PopenCommand( commandBuffer , "Unicast reply from" , 15 , popen_buffer, 50 );
    MIRACASTLOG_TRACE("Exiting...");
    return returnValue;
}

void MiracastController::Controller_Thread(void *args)
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    bool    new_thunder_req_client_connection_sent = false,
            another_thunder_req_client_connection_sent = false,
            session_restart_required = false,
            p2p_group_instance_alive = false;

    MIRACASTLOG_TRACE("Entering...");

    while (nullptr != m_controller_thread)
    {
        std::string event_buffer;
        event_buffer.clear();

        MIRACASTLOG_TRACE("!!! Waiting for Event !!!\n");
        m_controller_thread->receive_message(&controller_msgq_data, CONTROLLER_MSGQ_SIZE, THREAD_RECV_MSG_INDEFINITE_WAIT);

        event_buffer = controller_msgq_data.msg_buffer;

        MIRACASTLOG_TRACE("!!! Received Action[%#08X]Data[%s] !!!\n", controller_msgq_data.state, event_buffer.c_str());

        if (CONTROLLER_SELF_ABORT == controller_msgq_data.state)
        {
            MIRACASTLOG_INFO("CONTROLLER_SELF_ABORT Received.\n");
            break;
        }

        switch (controller_msgq_data.msg_type)
        {
            case P2P_MSG:
            {
                MIRACASTLOG_TRACE("P2P_MSG type received");

                switch (controller_msgq_data.state)
                {
                    case CONTROLLER_GO_DEVICE_FOUND:
                    case CONTROLLER_GO_DEVICE_PROVISION:
                    case CONTROLLER_GO_DEVICE_LOST:
                    {
                        string deviceMAC;
                        string deviceType;
                        string modelName;
                        std::string wfdSubElements;

                        deviceMAC = parse_p2p_event_data(event_buffer.c_str(), "p2p_dev_addr");

                        if ( CONTROLLER_GO_DEVICE_LOST == controller_msgq_data.state )
                        {
                            size_t found;
                            int i = 0;

                            MIRACASTLOG_INFO("CONTROLLER_GO_DEVICE_LOST Received");
                            for (auto devices : m_deviceInfoList)
                            {
                                found = devices->deviceMAC.find(deviceMAC);
                                if (found != std::string::npos)
                                {
                                    delete devices;
                                    m_deviceInfoList.erase(m_deviceInfoList.begin() + i);
                                    break;
                                }
                                i++;
                            }
                        }
                        else
                        {
                            std::string authType = "pbc";
                            deviceType = parse_p2p_event_data(event_buffer.c_str(), "pri_dev_type");
                            modelName = parse_p2p_event_data(event_buffer.c_str(), "name");

                            if ( CONTROLLER_GO_DEVICE_FOUND == controller_msgq_data.state )
                            {
                                MIRACASTLOG_INFO("CONTROLLER_GO_DEVICE_FOUND Received");
                            }
                            else
                            {
                                MIRACASTLOG_INFO("CONTROLLER_GO_DEVICE_PROVISION Received");
                                if (std::string::npos != event_buffer.find("P2P-PROV-DISC-SHOW-PIN"))
                                {
                                    std::istringstream iss(event_buffer);
                                    std::string token;

                                    // Ignore the first two tokens (P2P-PROV-DISC-SHOW-PIN and the MAC address)
                                    iss >> token;

                                    iss >> token;

                                    // Get the third token which is PIN
                                    iss >> token;
                                    MIRACASTLOG_INFO("!!!! P2P-PROV-DISC-SHOW-PIN is [%s] !!!!",token.c_str());
                                    authType = std::move(token);
                                }
                            }

                            create_DeviceCacheData(std::move(deviceMAC),std::move(authType),std::move(modelName),std::move(deviceType),true);
                            wfdSubElements = parse_p2p_event_data(event_buffer.c_str(), "wfd_dev_info");
                            #if 0
                                device->isCPSupported = ((strtol(wfdSubElements.c_str(), nullptr, 16) >> 32) && 256);
                                device->deviceRole = (DEVICEROLE)((strtol(wfdSubElements.c_str(), nullptr, 16) >> 32) && 3);
                            #endif
                            MIRACASTLOG_TRACE("Device data parsed & stored successfully");
                        }
                    }
                    break;
                    case CONTROLLER_GO_NEG_REQUEST:
                    {
                        MIRACASTLOG_INFO("CONTROLLER_GO_NEG_REQUEST Received\n");
                        std::string received_mac_address;
                        size_t space_find = event_buffer.find(" ");
                        size_t dev_str = event_buffer.find("dev_passwd_id");
                        if ((space_find != std::string::npos) && (dev_str != std::string::npos))
                        {
                            received_mac_address = event_buffer.substr(space_find, dev_str - space_find);
                            REMOVE_SPACES(received_mac_address);
                        }

                        create_DeviceCacheData(received_mac_address,"pbc","Miracast-Source","unknown",false);
                        std::string device_name = get_device_name(received_mac_address);

                        if ( get_WFDSourceMACAddress().empty())
                        {
                            if ( false == new_thunder_req_client_connection_sent )
                            {
                                new_thunder_req_client_connection_sent = true;
                                notify_ConnectionRequest(std::move(device_name),std::move(received_mac_address));
                                MIRACASTLOG_INFO("!!! Connection Request reported waiting for user action !!!\n");
                            }
                            else
                            {
                                MIRACASTLOG_WARNING("!!! Another connect request has Received while new connection inprogress !!!\n");
                            }
                        }
                        else
                        {
                            if (0 == (received_mac_address.compare(get_WFDSourceMACAddress())))
                            {
                                MIRACASTLOG_WARNING("Duplicate Connect Request has Received\n");
                            }
                            else
                            {
                                if ( false == another_thunder_req_client_connection_sent )
                                {
                                    notify_ConnectionRequest(std::move(device_name),std::move(received_mac_address));
                                    another_thunder_req_client_connection_sent = true;
                                    MIRACASTLOG_INFO("!!! New Connection Request reported waiting for user action !!!\n");
                                }
                                else
                                {
                                    //  Need to handle connect request received evenafter connection already established with other client
                                    MIRACASTLOG_ERROR("!!! 3rd connect request has Received while existing is inprogress MAC[%s][%s] !!!\n",
                                                        received_mac_address.c_str(),
                                                        device_name.c_str());
                                }
                            }
                        }
                    }
                    break;
                    case CONTROLLER_GO_GROUP_STARTED:
                    case CONTROLLER_GO_NEG_FAILURE:
                    case CONTROLLER_GO_GROUP_FORMATION_FAILURE:
                    {
                        MiracastServiceReasonCode error_code = WPEFramework::Exchange::IMiracastService::REASON_CODE_GENERIC_FAILURE;

                        if ( CONTROLLER_GO_GROUP_STARTED == controller_msgq_data.state )
                        {
                            std::string remote_address = "",
                                        local_address  = "";
                            std::string src_dev_ip = "",
                                        src_dev_mac = "",
                                        src_dev_name = "",
                                        sink_dev_ip = "";
                            std::string modelName = "Miracast-Source",
                                        authType = "pbc",
                                        deviceType = "unknown",
                                        result = "";
                            m_groupInfo = new GroupInfo();
                            // Initialize all GroupInfo members to safe defaults
                            m_groupInfo->interface.clear();
                            m_groupInfo->isGO = false;
                            m_groupInfo->SSID.clear();
                            m_groupInfo->goDevAddr.clear();
                            m_groupInfo->ipAddr.clear();
                            m_groupInfo->ipMask.clear();
                            m_groupInfo->srcDevIPAddr.clear();
                            m_groupInfo->localIPAddr.clear();
                            size_t found = event_buffer.find("client");
                            size_t found_space = event_buffer.find(" ");

                            MIRACASTLOG_TRACE("CONTROLLER_GO_GROUP_STARTED Received");

                            m_groupInfo->goDevAddr = parse_p2p_event_data(event_buffer.c_str(), "go_dev_addr");

                            if (found != std::string::npos)
                            {
                                MIRACASTLOG_INFO("!!!! P2P GROUP STARTED IN CLIENT MODE !!!!");
                                m_groupInfo->ipAddr = parse_p2p_event_data(event_buffer.c_str(), "ip_addr");
                                m_groupInfo->ipMask = parse_p2p_event_data(event_buffer.c_str(), "ip_mask");
                                m_groupInfo->srcDevIPAddr = parse_p2p_event_data(event_buffer.c_str(), "go_ip_addr");
                                m_groupInfo->SSID = parse_p2p_event_data(event_buffer.c_str(), "ssid");

                                std::size_t firstDash = m_groupInfo->SSID.find("-");
                                if (firstDash != std::string::npos)
                                {
                                    std::size_t secondDash = m_groupInfo->SSID.find("-", firstDash + 1);
                                    if (secondDash != std::string::npos)
                                    {
                                        result = m_groupInfo->SSID.substr(secondDash + 1);
                                        if (!result.empty())
                                        {
                                            modelName.clear();
                                            modelName = result.c_str();
                                        }
                                    }
                                    MIRACASTLOG_INFO("#### Parsed Device Name[%s] from ssid[%s] field of P2P GO STARTED[%s]####",
                                                        modelName.c_str(),
                                                        m_groupInfo->SSID.c_str(),
                                                        event_buffer.c_str());
                                }

                                size_t found_client = event_buffer.find("client");
                                m_groupInfo->interface = event_buffer.substr(found_space, found_client - found_space);
                                REMOVE_SPACES(m_groupInfo->interface);

                                if (getenv("GET_PACKET_DUMP") != nullptr)
                                {
                                    std::string tcpdump;
                                    tcpdump.append("tcpdump -i ");
                                    tcpdump.append(m_groupInfo->interface);
                                    tcpdump.append(" -s 65535 -w /opt/p2p_cli_dump.pcap &");
                                    MIRACASTLOG_VERBOSE("Dump command to execute - %s", tcpdump.c_str());
                                    MiracastCommon::execute_SystemCommand(tcpdump.c_str());
                                }

                                std::string default_gw_ip = "";

                                // STB is a client in the p2p group
                                m_groupInfo->isGO = false;
                                m_groupInfo->localIPAddr = start_DHCPClient(m_groupInfo->interface, default_gw_ip);
                                if (m_groupInfo->localIPAddr.empty())
                                {
                                    MIRACASTLOG_ERROR("Local IP address is not obtained");
                                }
                                else
                                {
                                    if (m_groupInfo->srcDevIPAddr.empty())
                                    {
                                        MIRACASTLOG_INFO("Could be Persistent Group checking default_gw_ip [%s]\n", default_gw_ip.c_str());
                                        m_groupInfo->srcDevIPAddr.append(default_gw_ip);
                                    }
                                    remote_address = m_groupInfo->srcDevIPAddr;
                                    local_address = m_groupInfo->localIPAddr;
                                }
                            }
                            else
                            {
                                MIRACASTLOG_INFO("!!!! P2P GROUP STARTED IN GO MODE !!!!");
                                size_t found_go = event_buffer.find("GO");
                                m_groupInfo->interface = event_buffer.substr(found_space, found_go - found_space);
                                REMOVE_SPACES(m_groupInfo->interface);

                                if (getenv("GET_PACKET_DUMP") != nullptr)
                                {
                                    std::string tcpdump;
                                    tcpdump.append("tcpdump -i ");
                                    tcpdump.append(m_groupInfo->interface);
                                    tcpdump.append(" -s 65535 -w /opt/p2p_go_dump.pcap &");
                                    MIRACASTLOG_VERBOSE("Dump command to execute - %s", tcpdump.c_str());
                                    MiracastCommon::execute_SystemCommand(tcpdump.c_str());
                                }

                                local_address = start_DHCPServer( m_groupInfo->interface );
                                m_groupInfo->isGO = true;

                                std::string mac_address = get_WFDSourceMACAddress();
                                std::string peer_iface_mac = get_SourcePeerIface(mac_address);
                                char command[128] = {0};
                                std::string popen_buffer = "";
                                sprintf( command, "awk '$4 == \"%s\" && $4 !~ /incomplete/ {print $1}' /proc/net/arp", peer_iface_mac.c_str());

                                MiracastCommon::execute_PopenCommand( command , nullptr , 15 , popen_buffer , 1000000 );
                                if (!popen_buffer.empty())
                                {
                                    remote_address = std::move(popen_buffer);
                                    if ( false == getConnectionStatusByARPING(remote_address.c_str(),m_groupInfo->interface.c_str()))
                                    {
                                        remove_ARPEntry(remote_address);
                                        remote_address.clear();
                                        MIRACASTLOG_ERROR("#### ARPING failed so clearing remote_address to report [WPEFramework::Exchange::IMiracastService::REASON_CODE_GENERIC_FAILURE] ####");
                                    }
                                }
                            }

                            create_DeviceCacheData(m_groupInfo->goDevAddr,std::move(authType),std::move(modelName),std::move(deviceType),false);

                            if (!remote_address.empty())
                            {
                                m_groupInfo->srcDevIPAddr = remote_address;
                                src_dev_ip = std::move(remote_address);
                                sink_dev_ip = std::move(local_address);
                                src_dev_mac = get_WFDSourceMACAddress();;
                                src_dev_name = get_WFDSourceName();

                                if (!m_connect_req_notified && src_dev_mac.empty() && src_dev_name.empty())
                                {
                                    src_dev_mac = m_groupInfo->goDevAddr;
                                    src_dev_name = get_device_name(src_dev_mac);
                                    set_WFDSourceMACAddress(src_dev_mac);
                                    set_WFDSourceName(src_dev_name);
                                }
                                MIRACASTLOG_INFO("#### MCAST-TRIAGE-OK-LAUNCH LAUNCH REQ FOR SRC_NAME[%s] SRC_MAC[%s] SRC_IP[%s] SINK_IP[%s] ConnectReq[%u]####",
                                                    src_dev_name.c_str(),
                                                    src_dev_mac.c_str(),
                                                    src_dev_ip.c_str(),
                                                    sink_dev_ip.c_str(),
                                                    m_connect_req_notified);
                                if (nullptr != m_notify_handler)
                                {
                                    m_notify_handler->onMiracastServiceLaunchRequest(std::move(src_dev_ip),
                                                                                     std::move(src_dev_mac),
                                                                                     std::move(src_dev_name),
                                                                                     std::move(sink_dev_ip),
                                                                                     m_connect_req_notified );
                                }
                                checkAndInitiateP2PBackendDiscovery();
                                session_restart_required = false;
                                p2p_group_instance_alive = true;
                                m_connect_req_notified = false;
                            }
                            else
                            {
                                error_code = WPEFramework::Exchange::IMiracastService::REASON_CODE_GENERIC_FAILURE;
                                session_restart_required = true;
                                MIRACASTLOG_ERROR("!!!! Unable to get the Source Device IP and Terminating Group Here !!!!");
                                remove_P2PGroupInstance();
                            }
                        }
                        else
                        {
                            if ( CONTROLLER_GO_GROUP_FORMATION_FAILURE == controller_msgq_data.state )
                            {
                                error_code = WPEFramework::Exchange::IMiracastService::REASON_CODE_P2P_GROUP_FORMATION_FAILURE;
                                MIRACASTLOG_ERROR("#### MCAST-TRIAGE-NOK CONTROLLER_GO_GROUP_FORMATION_FAILURE ####");
                            }
                            else if ( CONTROLLER_GO_NEG_FAILURE == controller_msgq_data.state )
                            {
                                error_code = WPEFramework::Exchange::IMiracastService::REASON_CODE_P2P_GROUP_NEGOTIATION_FAILURE;
                                MIRACASTLOG_ERROR("#### MCAST-TRIAGE-NOK CONTROLLER_GO_NEG_FAILURE ####");
                            }

                            if ( p2p_group_instance_alive )
                            {
                                MIRACASTLOG_ERROR("#### MCAST-TRIAGE-NOK [GROUP_FORMATION/NEG_FAILURE - %#08X] AFTER P2P GROUP STARTED ####",
                                                    controller_msgq_data.state );
                                p2p_group_instance_alive = false;
                            }
                            m_connect_req_notified = false;
                        }

                        if ( true == session_restart_required )
                        {
                            if (nullptr != m_notify_handler)
                            {
                                std::string mac_address = get_WFDSourceMACAddress();
                                std::string device_name = get_WFDSourceName();
                                m_notify_handler->onMiracastServiceClientConnectionError(std::move(mac_address), std::move(device_name), error_code );
                            }
                            MIRACASTLOG_INFO("!!! Restarting Session !!!");
                            restart_session(false);
                            if (m_start_discovering_enabled){
                                discover_devices();
                            }
                            session_restart_required = false;
                        }
                    }
                    break;
                    case CONTROLLER_GO_GROUP_REMOVED:
                    {
                        MIRACASTLOG_INFO("CONTROLLER_GO_GROUP_REMOVED Received\n");
                        if ( p2p_group_instance_alive )
                        {
                            std::string device_name = get_NewSourceName(),
                                        mac_address = get_NewSourceMACAddress();

                            if ( ! mac_address.empty())
                            {
                                MIRACASTLOG_INFO("!!!! Cached Connect Request found[%s][%s] and trying to connect it after 5sec !!!!",
                                                    device_name.c_str(),
                                                    mac_address.c_str());
                                sleep(5);
                                connect_device(std::move(mac_address),std::move(device_name));
                                reset_NewSourceName();
                                reset_NewSourceMACAddress();
                            }
                            else
                            {
                                MIRACASTLOG_INFO("!!!! Cached Connect Request not found !!!!");
                            }
                        }
                        new_thunder_req_client_connection_sent = false;
                        another_thunder_req_client_connection_sent = false;
                        session_restart_required = true;
                        p2p_group_instance_alive = false;
                    }
                    break;
                    case CONTROLLER_GO_STOP_FIND:
                    {
                        MIRACASTLOG_TRACE("[CONTROLLER_GO_STOP_FIND] Received");
                    }
                    break;
                    case CONTROLLER_GO_NEG_SUCCESS:
                    {
                        std::string current_device_mac = get_WFDSourceMACAddress();
                        std::string peer_iface_mac = parse_p2p_event_data(event_buffer.c_str(), "peer_iface");
                        MIRACASTLOG_INFO("[CONTROLLER_GO_NEG_SUCCESS] Received");
                        set_SourcePeerIface(current_device_mac,std::move(peer_iface_mac));
                    }
                    break;
                    case CONTROLLER_GO_GROUP_FORMATION_SUCCESS:
                    {
                        MIRACASTLOG_INFO("[CONTROLLER_GO_GROUP_FORMATION_SUCCESS] Received");
                    }
                    break;
                    case CONTROLLER_GO_EVENT_ERROR:
                    case CONTROLLER_GO_UNKNOWN_EVENT:
                    {
                        MIRACASTLOG_ERROR("[GO_EVENT_ERROR/GO_UNKNOWN_EVENT] Received");
                    }
                    break;
                    default:
                    {
                        MIRACASTLOG_ERROR("!!! Invalid state Received[%#08X]Data[%s] with P2P_MSG !!!\n", controller_msgq_data.state, event_buffer.c_str());
                    }
                    break;
                }
            }
            break;
            case CONTRLR_FW_MSG:
            {
                MIRACASTLOG_TRACE("CONTRLR_FW_MSG type received");
                switch (controller_msgq_data.state)
                {
                    case CONTROLLER_START_DISCOVERING:
                    case CONTROLLER_STOP_DISCOVERING:
                    case CONTROLLER_RESTART_DISCOVERING:
                    {
                        if (CONTROLLER_START_DISCOVERING == controller_msgq_data.state)
                        {
                            MIRACASTLOG_INFO("CONTROLLER_START_DISCOVERING Received\n");
                            set_WFDParameters();
                            discover_devices();
                            m_start_discovering_enabled = true;
                        }
                        else if (CONTROLLER_STOP_DISCOVERING == controller_msgq_data.state)
                        {
                            MIRACASTLOG_INFO("CONTROLLER_STOP_DISCOVERING Received\n");
                            stop_session(false);
                            m_start_discovering_enabled = false;
                            reset_WFDSourceMACAddress();
                            reset_WFDSourceName();
                            {
                                std::lock_guard<std::mutex> lock(m_stop_discovery_mutex);
                                ++m_stop_discovery_processed;
                            }
                            m_stop_discovery_cv.notify_all();
                            sleep(2);
                        }
                        else
                        {
                            std::string cached_mac_address = get_NewSourceMACAddress(),
                            mac_address = controller_msgq_data.source_dev_mac;
                            MIRACASTLOG_INFO("CONTROLLER_RESTART_DISCOVERING Received\n");
                            m_connectionStatus = false;

                            if ((!cached_mac_address.empty()) && ( 0 == mac_address.compare(cached_mac_address)))
                            {
                                reset_NewSourceMACAddress();
                                reset_NewSourceName();
                                MIRACASTLOG_INFO("[%s] Cached Device info removed...",cached_mac_address.c_str());
                            }
                            restart_session(false);
                            if (m_start_discovering_enabled){
                                discover_devices();
                            }
                        }
                        new_thunder_req_client_connection_sent = false;
                        another_thunder_req_client_connection_sent = false;
                        session_restart_required = true;
                        p2p_group_instance_alive = false;
                        m_connect_req_notified = false;
                    }
                    break;
                    case CONTROLLER_CONNECT_REQ_FROM_THUNDER:
                    {
                        MIRACASTLOG_INFO("CONTROLLER_CONNECT_REQ_FROM_THUNDER Received");
                        std::string mac_address = controller_msgq_data.source_dev_mac;
                        std::string device_name = get_device_name(mac_address);

                        if ( false == p2p_group_instance_alive )
                        {
                            connect_device(std::move(mac_address),std::move(device_name));
                            new_thunder_req_client_connection_sent = false;
                            another_thunder_req_client_connection_sent = false;
                            session_restart_required = true;
                        }
                        else
                        {
                            if ( get_NewSourceMACAddress().empty())
                            {
                                MIRACASTLOG_INFO("!!! Caching New Connection until P2P Group remove properly !!!");
                                set_NewSourceMACAddress(std::move(mac_address));
                                set_NewSourceName(std::move(device_name));
                            }
                            else
                            {
                                MIRACASTLOG_ERROR("!!! Unable to Cache Connection[%s - %s] as [%s - %s] was already cached !!!",
                                                    device_name.c_str(),
                                                    mac_address.c_str(),
                                                    get_NewSourceName().c_str(),
                                                    get_NewSourceMACAddress().c_str());
                            }
                        }
                    }
                    break;
                    case CONTROLLER_FLUSH_CURRENT_SESSION:
                    {
                        MIRACASTLOG_INFO("CONTROLLER_FLUSH_CURRENT_SESSION Received\n");
                        remove_P2PGroupInstance();
                    }
                    break;
                    case CONTROLLER_CONNECT_REQ_REJECT:
                    case CONTROLLER_CONNECT_REQ_TIMEOUT:
                    {
                        if ( CONTROLLER_CONNECT_REQ_REJECT == controller_msgq_data.state )
                        {
                            MIRACASTLOG_INFO("CONTROLLER_CONNECT_REQ_REJECT Received\n");
                        }
                        else
                        {
                            MIRACASTLOG_INFO("CONTROLLER_CONNECT_REQ_TIMEOUT Received\n");
                        }
                        new_thunder_req_client_connection_sent = false;
                        another_thunder_req_client_connection_sent = false;
                    }
                    break;
                    case CONTROLLER_SWITCH_LAUNCH_REQ_CTX:
                    {
                        MIRACASTLOG_INFO("Launch Request to be notified from here");
                        if (nullptr != m_notify_handler)
                        {
                            MIRACASTLOG_INFO("#### MCAST-TRIAGE-OK-LAUNCH LAUNCH REQ FOR SRC_NAME[%s] SRC_MAC[%s] SRC_IP[%s] SINK_IP[%s] ####",
                                                    controller_msgq_data.source_dev_name,
                                                    controller_msgq_data.source_dev_mac,
                                                    controller_msgq_data.source_dev_ip,
                                                    controller_msgq_data.sink_dev_ip);
                            m_notify_handler->onMiracastServiceLaunchRequest( controller_msgq_data.source_dev_ip,
                                                                              controller_msgq_data.source_dev_mac,
                                                                              controller_msgq_data.source_dev_name,
                                                                              controller_msgq_data.sink_dev_ip,
                                                                              true );
                        }
                    }
                    break;
                    default:
                    {
                        MIRACASTLOG_ERROR("!!! Invalid state Received[%#08X]Data[%s] with CONTRLR_FW_MSG !!!", controller_msgq_data.state, event_buffer.c_str());
                    }
                    break;
                }
            }
            break;
            default:
            {
                MIRACASTLOG_ERROR("!!! Invalid MsgType Received[%#08X]Data[%s]  !!!", controller_msgq_data.msg_type, event_buffer.c_str());
            }
            break;
        }        
    }
    MIRACASTLOG_TRACE("Exiting...");
}

/* coverity[pass_by_value : FALSE] */
void MiracastController::send_thundermsg_to_controller_thread(CONTROLLER_MSGQ_STRUCT controller_msgq_data)
{
    MIRACASTLOG_TRACE("Entering...");
    if (nullptr != m_controller_thread)
    {
        MIRACASTLOG_INFO("Msg to Controller Action[%#08X]", controller_msgq_data.state);
        controller_msgq_data.msg_type = CONTRLR_FW_MSG;
        if (CONTROLLER_STOP_DISCOVERING == controller_msgq_data.state)
        {
            // Count and post under the same lock so the queue order matches the counter order.
            std::lock_guard<std::mutex> lock(m_stop_discovery_mutex);
            ++m_stop_discovery_posted;
            m_controller_thread->send_message(&controller_msgq_data, CONTROLLER_MSGQ_SIZE);
        }
        else
        {
            m_controller_thread->send_message(&controller_msgq_data, CONTROLLER_MSGQ_SIZE);
        }
    }
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::set_enable(bool is_enabled)
{
    MIRACASTLOG_TRACE("Entering...");

    if ( true == is_enabled)
    {
        MIRACASTLOG_INFO("MIRACAST_SERVICE_WFD_START Received");
        m_start_discovering_enabled = true;
        set_WFDParameters();
        discover_devices();
    }
    else
    {
        MIRACASTLOG_INFO("MIRACAST_SERVICE_WFD_STOP Received");
        m_start_discovering_enabled = false;
        stop_session(true);
    }
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::setP2PBackendDiscovery(bool is_enabled)
{
    MIRACASTLOG_TRACE("Entering [%x]...",is_enabled);
    m_p2p_backend_discovery = is_enabled;
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::restart_session_discovery(const std::string& mac_address)
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    MIRACASTLOG_TRACE("Entering...");
    MIRACASTLOG_INFO("[MIRACAST_SERVICE_WFD_RESTART][%s]",mac_address.c_str());
    if ( !mac_address.empty())
    {
        strncpy(controller_msgq_data.source_dev_mac, mac_address.c_str(),sizeof(controller_msgq_data.source_dev_mac));
        controller_msgq_data.source_dev_mac[sizeof(controller_msgq_data.source_dev_mac) - 1] = '\0';
    }
    controller_msgq_data.state = CONTROLLER_RESTART_DISCOVERING;
    send_thundermsg_to_controller_thread(controller_msgq_data);
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::flush_current_session(void )
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    MIRACASTLOG_TRACE("Entering...");
    MIRACASTLOG_INFO("[MIRACAST_SERVICE_FLUSH_SESSION]");
    controller_msgq_data.state = CONTROLLER_FLUSH_CURRENT_SESSION;
    send_thundermsg_to_controller_thread(controller_msgq_data);
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::accept_client_connection(const std::string& is_accepted)
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};

    MIRACASTLOG_TRACE("Entering...");
    if ("Accept" == is_accepted)
    {
        MIRACASTLOG_INFO("[MIRACAST_SERVICE_ACCEPT_CLIENT]");
        strncpy(controller_msgq_data.source_dev_mac, m_current_device_mac_addr.c_str(),sizeof(controller_msgq_data.source_dev_mac));
        controller_msgq_data.source_dev_mac[sizeof(controller_msgq_data.source_dev_mac) - 1] = '\0';
        controller_msgq_data.state = CONTROLLER_CONNECT_REQ_FROM_THUNDER;
    }
    else
    {
        MIRACASTLOG_INFO("[MIRACAST_SERVICE_REJECT_CLIENT]");
        controller_msgq_data.state = CONTROLLER_CONNECT_REQ_REJECT;
    }
    MIRACASTLOG_INFO("!!!! DEVICE[%s - %s] Connection Request has '%s' !!!!",
                        m_current_device_name.c_str(),
                        m_current_device_mac_addr.c_str(),
                        is_accepted.c_str());
    m_current_device_name.clear();
    m_current_device_mac_addr.clear();
    send_thundermsg_to_controller_thread(controller_msgq_data);
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::switch_launch_request_context(const std::string& source_dev_ip,const std::string& source_dev_mac,const std::string& source_dev_name,const std::string& sink_dev_ip)
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    MIRACASTLOG_TRACE("Entering...");
    if (( !source_dev_ip.empty()) && ( !source_dev_mac.empty()) && ( !sink_dev_ip.empty()) && ( !source_dev_name.empty()))
    {
        MIRACASTLOG_INFO("[MIRACAST_SERVICE_WFD_SWITCH_CTX_FOR_LAUNCH_REQ]source_dev_ip[%s]source_dev_mac[%s]sink_dev_ip[%s]source_dev_name[%s]",
                            source_dev_ip.c_str(),
                            source_dev_mac.c_str(),
                            sink_dev_ip.c_str(),
                            source_dev_name.c_str());
        strncpy(controller_msgq_data.source_dev_ip, source_dev_ip.c_str(),sizeof(controller_msgq_data.source_dev_ip));
        controller_msgq_data.source_dev_ip[sizeof(controller_msgq_data.source_dev_ip) - 1] = '\0';
        strncpy(controller_msgq_data.source_dev_mac, source_dev_mac.c_str(),sizeof(controller_msgq_data.source_dev_mac));
        controller_msgq_data.source_dev_mac[sizeof(controller_msgq_data.source_dev_mac) - 1] = '\0';
        strncpy(controller_msgq_data.source_dev_name, source_dev_name.c_str(),sizeof(controller_msgq_data.source_dev_name));
        controller_msgq_data.source_dev_name[sizeof(controller_msgq_data.source_dev_name) - 1] = '\0';
        strncpy(controller_msgq_data.sink_dev_ip, sink_dev_ip.c_str(),sizeof(controller_msgq_data.sink_dev_ip));
        controller_msgq_data.sink_dev_ip[sizeof(controller_msgq_data.sink_dev_ip) - 1] = '\0';
        controller_msgq_data.state = CONTROLLER_SWITCH_LAUNCH_REQ_CTX;
        send_thundermsg_to_controller_thread(controller_msgq_data);
    }
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::start_discoveryAsync(void)
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    MIRACASTLOG_TRACE("Entering...");
    MIRACASTLOG_INFO("MIRACAST_SERVICE_WFD_START");
    controller_msgq_data.state = CONTROLLER_START_DISCOVERING;
    send_thundermsg_to_controller_thread(controller_msgq_data);
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::stop_discoveryAsync(void)
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    MIRACASTLOG_TRACE("Entering...");
    MIRACASTLOG_INFO("MIRACAST_SERVICE_WFD_STOP");
    controller_msgq_data.state = CONTROLLER_STOP_DISCOVERING;
    send_thundermsg_to_controller_thread(controller_msgq_data);
    MIRACASTLOG_TRACE("Exiting...");
}

bool MiracastController::stop_discoveryAndWait(uint32_t timeout_ms)
{
    MIRACASTLOG_TRACE("Entering...");
    if (nullptr == m_controller_thread)
    {
        MIRACASTLOG_ERROR("Controller thread not available");
        return false;
    }
    stop_discoveryAsync();

    std::unique_lock<std::mutex> lock(m_stop_discovery_mutex);
    const uint64_t target = m_stop_discovery_posted;
    bool completed = m_stop_discovery_cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                                   [this, target] { return m_stop_discovery_processed >= target; });
    MIRACASTLOG_INFO("MIRACAST_SERVICE_WFD_STOP %s", completed ? "completed" : "timed out");
    MIRACASTLOG_TRACE("Exiting...");
    return completed;
}

void MiracastController::restart_discoveryAsync(void)
{
    CONTROLLER_MSGQ_STRUCT controller_msgq_data = {0};
    MIRACASTLOG_TRACE("Entering...");
    MIRACASTLOG_INFO("MIRACAST_SERVICE_WFD_RESTART");
    controller_msgq_data.state = CONTROLLER_STOP_DISCOVERING;
    send_thundermsg_to_controller_thread(controller_msgq_data);
    controller_msgq_data.state = CONTROLLER_START_DISCOVERING;
    send_thundermsg_to_controller_thread(controller_msgq_data);
    MIRACASTLOG_TRACE("Exiting...");
}

void MiracastController::set_WFDSourceMACAddress(std::string MAC_Addr)
{
    m_connected_mac_addr = std::move(MAC_Addr);
}

void MiracastController::set_WFDSourceName(std::string device_name)
{
    m_connected_device_name = std::move(device_name);
}

std::string MiracastController::get_WFDSourceName(void)
{
    return m_connected_device_name;
}

std::string MiracastController::get_WFDSourceMACAddress(void)
{
    return m_connected_mac_addr;
}

void MiracastController::reset_WFDSourceMACAddress(void)
{
    m_connected_mac_addr.clear();
}

void MiracastController::reset_WFDSourceName(void)
{
    m_connected_device_name.clear();
}

void MiracastController::set_SourcePeerIface(std::string& devMac, const std::string& peer_iface_mac)
{
    MIRACASTLOG_TRACE("Entering...");
    DeviceInfo *device_info_ptr = MiracastController::get_device_details(devMac);
    if ( nullptr != device_info_ptr )
    {
        device_info_ptr->peer_iface = peer_iface_mac.c_str();
        MIRACASTLOG_INFO("Updating peer_iface as [%s]",peer_iface_mac.c_str());
    }
    MIRACASTLOG_TRACE("Exiting...");
}

std::string MiracastController::get_SourcePeerIface(std::string& devMac)
{
    std::string peer_iface_mac = "";
    MIRACASTLOG_TRACE("Entering...");
    DeviceInfo *device_info_ptr = MiracastController::get_device_details(devMac);
    if ( nullptr != device_info_ptr )
    {
        peer_iface_mac = device_info_ptr->peer_iface;
        if (peer_iface_mac.empty())
        {
            peer_iface_mac = devMac.c_str();
        }
    }
    MIRACASTLOG_INFO("Retriving peer_iface [%s]",peer_iface_mac.c_str());
    MIRACASTLOG_TRACE("Exiting...");
    return peer_iface_mac;
}

void MiracastController::set_NewSourceMACAddress(std::string mac_address)
{
    m_new_device_mac_addr = std::move(mac_address);
}

void MiracastController::set_NewSourceName(std::string device_name)
{
    m_new_device_name = std::move(device_name);
}

std::string MiracastController::get_NewSourceName(void)
{
    return m_new_device_name;
}

std::string MiracastController::get_NewSourceMACAddress(void)
{
    return m_new_device_mac_addr;
}

void MiracastController::reset_NewSourceMACAddress(void)
{
    m_new_device_mac_addr.clear();
}

void MiracastController::reset_NewSourceName(void)
{
    m_new_device_name.clear();
}

void MiracastController::notify_ConnectionRequest(std::string device_name,std::string device_mac)
{
    MIRACASTLOG_TRACE("Entering...");
    m_current_device_name = device_name;
    m_current_device_mac_addr = device_mac;

    MIRACASTLOG_INFO("#### MCAST-TRIAGE-OK-CONNECT-REQ DEVICE[%s - %s] CONNECT REQUEST RECEIVED ####",
                        m_current_device_name.c_str(), 
                        m_current_device_mac_addr.c_str());
    m_connect_req_notified = true;

    if (nullptr != m_notify_handler)
    {
        m_notify_handler->onMiracastServiceClientConnectionRequest(std::move(device_mac), std::move(device_name));
    }
    MIRACASTLOG_TRACE("Exiting...");
}

void ControllerThreadCallback(void *args)
{
    MiracastController *miracast_ctrler_obj = (MiracastController *)args;
    MIRACASTLOG_TRACE("Entering...");
    sleep(1);
    if ( nullptr != miracast_ctrler_obj )
    {
        miracast_ctrler_obj->Controller_Thread(nullptr);
    }
    MIRACASTLOG_TRACE("Exiting...");
}
