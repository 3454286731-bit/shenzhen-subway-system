/**
 * 深圳地铁AI攻略查询 (CGI程序)
 * 调用百度文心一言API，根据用户输入的地铁站名称生成周边攻略
 *
 * 使用前请设置环境变量：
 *   BAIDU_API_KEY     - 百度智能云API Key
 *   BAIDU_SECRET_KEY  - 百度智能云Secret Key
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <ctype.h>
#include <windows.h>
#include <winhttp.h>

#define MAX_NAME_LENGTH 50
#define API_TIMEOUT 60
#define MAX_CONTENT_LEN 8192

/* ========== 函数声明 ========== */

char* extract_access_token(const char* json);
char* execute_curl_command(const char* command);
char* get_access_token();
void trimString(char* str);
void urlDecode(char* dest, const char* src);
void escapeHtml(char* dest, const char* src, size_t destSize);
void get_ai_strategy(const char* station_name, const char* access_token);
void escapeJavaScriptString(char* dest, const char* src, size_t destSize);

/* ========== 工具函数 ========== */

void trimString(char* str) {
    if (!str) return;
    int start = 0;
    while (str[start] && (isspace((unsigned char)str[start]) || str[start] == '\r' || str[start] == '\n'))
        start++;
    int end = (int)strlen(str) - 1;
    while (end >= start && (isspace((unsigned char)str[end]) || str[end] == '\r' || str[end] == '\n'))
        end--;
    str[end + 1] = '\0';
    if (start > 0)
        memmove(str, str + start, end - start + 2);
}

void urlDecode(char* dest, const char* src) {
    while (*src) {
        if (*src == '%') {
            int hex1 = toupper(*(src+1)) - '0';
            hex1 -= (hex1 > 9) ? 7 : 0;
            int hex2 = toupper(*(src+2)) - '0';
            hex2 -= (hex2 > 9) ? 7 : 0;
            *dest++ = (char)(hex1 * 16 + hex2);
            src += 3;
        } else if (*src == '+') {
            *dest++ = ' ';
            src++;
        } else {
            *dest++ = *src++;
        }
    }
    *dest = '\0';
}

void escapeHtml(char* dest, const char* src, size_t destSize) {
    if (!dest || !src || destSize == 0) return;
    size_t i = 0, j = 0;
    while (src[i] && j < destSize - 1) {
        switch (src[i]) {
            case '<':  if (j+4 < destSize) { memcpy(dest+j, "&lt;", 4); j+=4; } break;
            case '>':  if (j+4 < destSize) { memcpy(dest+j, "&gt;", 4); j+=4; } break;
            case '"':  if (j+6 < destSize) { memcpy(dest+j, "&quot;", 6); j+=6; } break;
            case '\'': if (j+5 < destSize) { memcpy(dest+j, "&#39;", 5); j+=5; } break;
            case '&':  if (j+5 < destSize) { memcpy(dest+j, "&amp;", 5); j+=5; } break;
            default:   dest[j++] = src[i]; break;
        }
        i++;
    }
    dest[j] = '\0';
}

void escapeJavaScriptString(char* dest, const char* src, size_t destSize) {
    if (!dest || !src || destSize == 0) return;

    size_t i = 0, j = 0;
    while (src[i] != '\0' && j < destSize - 1) {
        // 处理UTF-8多字节字符，直接复制不转义
        if ((src[i] & 0x80) != 0) {
            size_t bytes = 0;
            if ((src[i] & 0xE0) == 0xC0) bytes = 2;
            else if ((src[i] & 0xF0) == 0xE0) bytes = 3;
            else if ((src[i] & 0xF8) == 0xF0) bytes = 4;
            else bytes = 1;

            if (j + bytes < destSize) {
                memcpy(dest + j, src + i, bytes);
                j += bytes;
                i += bytes;
            } else break;
            continue;
        }

        switch (src[i]) {
            case '\'': if (j+2 < destSize) { dest[j++]='\\'; dest[j++]='\''; } break;
            case '"':  if (j+6 < destSize) { strcpy(dest+j, "&quot;"); j+=6; } break;
            case '\\': if (j+2 < destSize) { dest[j++]='\\'; dest[j++]='\\'; } break;
            case '\n': if (j+2 < destSize) { dest[j++]='\\'; dest[j++]='n'; } break;
            case '\r': if (j+2 < destSize) { dest[j++]='\\'; dest[j++]='r'; } break;
            case '\t': if (j+2 < destSize) { dest[j++]='\\'; dest[j++]='t'; } break;
            case '<':  if (j+4 < destSize) { memcpy(dest+j, "&lt;", 4); j+=4; } break;
            case '>':  if (j+4 < destSize) { memcpy(dest+j, "&gt;", 4); j+=4; } break;
            case '&':  if (j+5 < destSize) { memcpy(dest+j, "&amp;", 5); j+=5; } break;
            default:
                if (src[i] >= 32 && src[i] != 127)
                    dest[j++] = src[i];
                else if (j+3 < destSize) {
                    strcpy(dest+j, "[x]");
                    j+=3;
                }
                break;
        }
        i++;
    }
    dest[j] = '\0';
}

/* ========== API相关函数 ========== */

char* execute_curl_command(const char* command) {
    FILE* pipe = _popen(command, "r");
    if (!pipe) {
        printf("<p class=\"error\">curl命令执行失败，请安装curl并配置环境变量</p>\n");
        return NULL;
    }

    char* buffer = (char*)malloc(1);
    if (!buffer) { _pclose(pipe); return NULL; }
    buffer[0] = '\0';
    size_t buffer_size = 0;

    char chunk[1024];
    size_t read_size;
    while ((read_size = fread(chunk, 1, sizeof(chunk), pipe)) > 0) {
        buffer = (char*)realloc(buffer, buffer_size + read_size + 1);
        if (!buffer) { _pclose(pipe); return NULL; }
        memcpy(buffer + buffer_size, chunk, read_size);
        buffer_size += read_size;
    }
    _pclose(pipe);
    buffer[buffer_size] = '\0';
    return buffer;
}

char* extract_access_token(const char* json) {
    const char* start = strstr(json, "\"access_token\":\"");
    if (!start) return NULL;
    start += strlen("\"access_token\":\"");
    const char* end = strchr(start, '\"');
    if (!end) return NULL;

    size_t tokenLen = end - start;
    char* token = (char*)malloc(tokenLen + 1);
    if (!token) return NULL;
    strncpy(token, start, tokenLen);
    token[tokenLen] = '\0';
    return token;
}

char* get_access_token() {
    // 从环境变量读取API密钥（而非硬编码）
    const char* apiKey = getenv("BAIDU_API_KEY");
    const char* secretKey = getenv("BAIDU_SECRET_KEY");
    if (!apiKey || !secretKey) {
        printf("<p class=\"error\">未设置BAIDU_API_KEY或BAIDU_SECRET_KEY环境变量</p>\n");
        return NULL;
    }

    char command[1024];
    snprintf(command, sizeof(command),
        "curl -s -d \"grant_type=client_credentials&client_id=%s&client_secret=%s\" "
        "https://aip.baidubce.com/oauth/2.0/token --max-time %d",
        apiKey, secretKey, API_TIMEOUT);

    char* response = execute_curl_command(command);
    if (!response) return NULL;

    char* accessToken = extract_access_token(response);
    free(response);
    return accessToken;
}

void get_ai_strategy(const char* station_name, const char* access_token) {
    if (strlen(station_name) == 0) {
        printf("<p class=\"error\">请输入有效站点名称</p>\n");
        return;
    }
    if (!access_token) {
        printf("<p class=\"error\">未获取到访问令牌，请检查API密钥配置</p>\n");
        return;
    }

    // 转义站点名称，防止XSS
    char escName[200], jsName[200];
    escapeHtml(escName, station_name, sizeof(escName));
    escapeJavaScriptString(jsName, station_name, sizeof(jsName));

    // 输出加载界面
    printf("<div id=\"ai-container\" style=\"margin-top:24px; min-height:200px; position:relative;\">\n");
    printf("    <div id=\"loading-indicator\" style=\"position:absolute; top:0; left:0; right:0; bottom:0;"
           " background-color:#f5f5f5; border-radius:8px; display:flex; flex-direction:column;"
           " align-items:center; justify-content:center; z-index:10; transition:opacity 0.3s ease;\">\n");
    printf("        <div style=\"width:40px; height:40px; border:4px solid rgba(22,93,255,0.1);"
           " border-left-color:#165DFF; border-radius:50%%; animation:spin 1s linear infinite;"
           " margin-bottom:16px;\"></div>\n");
    printf("        <p style=\"color:#666;\">正在获取 %s 站的AI攻略，请耐心等待（可能需要40秒以上）...</p>\n", escName);
    printf("    </div>\n");
    printf("    <div id=\"ai-content\" style=\"opacity:0; position:relative; z-index:5;"
           " transition: opacity 0.5s ease 0.2s;\"></div>\n");
    printf("</div>\n");

    // 5秒后更新加载提示
    printf("<script>\n");
    printf("    setTimeout(function() {\n");
    printf("        var loader = document.getElementById('loading-indicator');\n");
    printf("        if (loader) {\n");
    printf("            loader.innerHTML = '<div style=\"text-align:center;padding:20px;\">' +\n");
    printf("                '<p style=\"color:#666;margin-bottom:16px;\">"
           "正在生成AI攻略，这可能需要40秒以上，请耐心等待...</p>' +\n");
    printf("                '<div style=\"width:40px;height:40px;border:4px solid rgba(22,93,255,0.1);"
           "border-left-color:#165DFF;border-radius:50%%;animation:spin 1s linear infinite;"
           "margin:0 auto;\"></div>' +\n");
    printf("                '</div>';\n");
    printf("        }\n");
    printf("    }, 5000);\n");
    printf("</script>\n");
    fflush(stdout);

    /* ===== WinHTTP调用百度文心一言API ===== */
    HINTERNET hSession = NULL, hConnect = NULL, hRequest = NULL;
    char content_buf[MAX_CONTENT_LEN] = "获取攻略失败，请稍后重试";

    hSession = WinHttpOpen(
        L"SubwayAI/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);

    if (hSession) {
        wchar_t hostname[256];
        MultiByteToWideChar(CP_UTF8, 0, "aip.baidubce.com", -1, hostname, 256);

        hConnect = WinHttpConnect(hSession, hostname, INTERNET_DEFAULT_HTTPS_PORT, 0);

        if (hConnect) {
            wchar_t urlPath[1024];
            swprintf(urlPath, 1024,
                L"/rpc/2.0/ai_custom/v1/wenxinworkshop/chat/eb-instant?access_token=%S",
                access_token);

            hRequest = WinHttpOpenRequest(hConnect, L"POST", urlPath, NULL,
                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);

            if (hRequest) {
                wchar_t headers[] = L"Content-Type: application/json";
                WinHttpAddRequestHeaders(hRequest, headers, -1, WINHTTP_ADDREQ_FLAG_ADD);

                char payload[1024];
                snprintf(payload, sizeof(payload),
                    "{\"messages\": [{\"role\": \"user\", \"content\": "
                    "\"请提供%s站周边的攻略、景点、交通详细信息\"}]}",
                    station_name);

                DWORD payloadSize = (DWORD)strlen(payload);
                if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                    (LPVOID)payload, payloadSize, payloadSize, 0)) {

                    if (WinHttpReceiveResponse(hRequest, NULL)) {
                        DWORD dwSize = 0, dwDownloaded = 0;
                        LPSTR pszOutBuffer = NULL;

                        if (WinHttpQueryDataAvailable(hRequest, &dwSize) && dwSize > 0) {
                            pszOutBuffer = (LPSTR)malloc(dwSize + 1);
                            if (pszOutBuffer) {
                                ZeroMemory(pszOutBuffer, dwSize + 1);
                                if (WinHttpReadData(hRequest, (LPVOID)pszOutBuffer,
                                    dwSize, &dwDownloaded)) {

                                    // 解析AI返回内容
                                    char* content_start = strstr(pszOutBuffer, "\"result\":\"");
                                    if (!content_start)
                                        content_start = strstr(pszOutBuffer, "\"content\":\"");

                                    if (content_start) {
                                        content_start += strlen("\"result\":\"");
                                        char* content_end = strchr(content_start, '\"');
                                        if (content_end) {
                                            size_t content_len = content_end - content_start;
                                            if (content_len > MAX_CONTENT_LEN - 1)
                                                content_len = MAX_CONTENT_LEN - 1;
                                            strncpy(content_buf, content_start, content_len);
                                            content_buf[content_len] = '\0';
                                        }
                                    } else {
                                        // 尝试提取错误信息
                                        char* error_start = strstr(pszOutBuffer, "\"error_msg\":\"");
                                        if (error_start) {
                                            error_start += strlen("\"error_msg\":\"");
                                            char* error_end = strchr(error_start, '\"');
                                            if (error_end) {
                                                size_t error_len = error_end - error_start;
                                                if (error_len > MAX_CONTENT_LEN - 1)
                                                    error_len = MAX_CONTENT_LEN - 1;
                                                strncpy(content_buf, error_start, error_len);
                                                content_buf[error_len] = '\0';
                                            }
                                        }
                                    }
                                }
                                free(pszOutBuffer);
                            }
                        }
                    }
                }
                WinHttpCloseHandle(hRequest);
            }
            WinHttpCloseHandle(hConnect);
        }
        WinHttpCloseHandle(hSession);
    }

    // 转义内容并输出到页面
    char escaped_content[MAX_CONTENT_LEN * 2];
    escapeJavaScriptString(escaped_content, content_buf, sizeof(escaped_content));

    printf("<script>\n");
    printf("    (function() {\n");
    printf("        var loader = document.getElementById('loading-indicator');\n");
    printf("        var contentEl = document.getElementById('ai-content');\n");
    printf("        if (!loader || !contentEl) return;\n");
    printf("        var contentHTML = '<div class=\"result-content\">' +\n");
    printf("            '<h3>%s站 AI攻略</h3>' +\n", jsName);
    printf("            '<div class=\"ai-content\">' +\n");
    printf("            '%s' +\n", escaped_content);
    printf("            '</div>' +\n");
    printf("            '</div>';\n");
    printf("        loader.style.opacity = '0';\n");
    printf("        setTimeout(function(){\n");
    printf("            loader.style.display = 'none';\n");
    printf("            contentEl.innerHTML = contentHTML;\n");
    printf("            contentEl.style.opacity = '1';\n");
    printf("        }, 300);\n");
    printf("    })();\n");
    printf("</script>\n");
}

/* ========== HTML模板 ========== */

static const char* HTML_STYLE =
    "        * { margin:0; padding:0; box-sizing:border-box; }\n"
    "        body {\n"
    "            font-family: 'Segoe UI', 'Microsoft YaHei', sans-serif;\n"
    "            background-color: #F2F3F5;\n"
    "            color: #1D2129;\n"
    "            line-height: 1.6;\n"
    "            padding: 20px 0;\n"
    "            margin: 0;\n"
    "        }\n"
    "        .container {\n"
    "            max-width: 1000px;\n"
    "            margin: 0 auto;\n"
    "            background-color: #FFFFFF;\n"
    "            border-radius: 8px;\n"
    "            box-shadow: 0 4px 12px rgba(0,0,0,0.05);\n"
    "            overflow: hidden;\n"
    "        }\n"
    "        .header {\n"
    "            background: linear-gradient(135deg, #165DFF, #0E42D2);\n"
    "            color: white;\n"
    "            padding: 30px 20px;\n"
    "            text-align: center;\n"
    "        }\n"
    "        .header h1 { margin:0; font-size:28px; font-weight:600; }\n"
    "        .menu { display:flex; background-color:#FFF; border-bottom:1px solid #E5E6EB; }\n"
    "        .menu-item {\n"
    "            padding: 16px 30px;\n"
    "            cursor: pointer;\n"
    "            font-weight: 500;\n"
    "            color: #4E5969;\n"
    "            transition: all 0.3s ease;\n"
    "            flex: 1;\n"
    "            text-align: center;\n"
    "            position: relative;\n"
    "        }\n"
    "        .menu-item:hover { color:#165DFF; background-color:#e8f3ff; }\n"
    "        .menu-item.active { color:#165DFF; font-weight:600; }\n"
    "        .menu-item.active::after {\n"
    "            content:''; position:absolute; bottom:-1px; left:0;\n"
    "            width:100%; height:3px; background-color:#165DFF;\n"
    "        }\n"
    "        .content { padding:30px; background-color:#FFF; }\n"
    "        .form-group { margin-bottom:24px; }\n"
    "        .form-group label { display:block; margin-bottom:8px; font-weight:500; color:#1D2129; font-size:14px; }\n"
    "        .form-group input {\n"
    "            width:100%; padding:12px 16px;\n"
    "            border:1px solid #E5E6EB; border-radius:8px; font-size:16px;\n"
    "        }\n"
    "        .form-group input:focus {\n"
    "            outline:none; border-color:#165DFF;\n"
    "            box-shadow:0 0 0 3px #e8f3ff;\n"
    "        }\n"
    "        .btn {\n"
    "            background-color:#165DFF; color:white;\n"
    "            padding:12px 24px; border:none; border-radius:8px;\n"
    "            cursor:pointer; font-size:16px; font-weight:500;\n"
    "        }\n"
    "        .btn:hover {\n"
    "            background-color:#0E42D2; transform:translateY(-2px);\n"
    "            box-shadow:0 4px 12px rgba(22,93,255,0.2);\n"
    "        }\n"
    "        .result-content {\n"
    "            margin-top:24px; padding:24px;\n"
    "            border:1px solid #E5E6EB; border-radius:8px;\n"
    "            background-color:#FFF;\n"
    "            box-shadow:0 4px 12px rgba(0,0,0,0.05);\n"
    "        }\n"
    "        .result-content h3 {\n"
    "            margin-top:0; margin-bottom:16px; color:#165DFF;\n"
    "            font-size:18px; font-weight:600;\n"
    "            padding-bottom:8px; border-bottom:1px solid #E5E6EB;\n"
    "        }\n"
    "        .mb-2 { margin-bottom:16px; color:#4E5969; }\n"
    "        .path-list { list-style-type:none; padding:0; }\n"
    "        .path-item {\n"
    "            display:flex; align-items:center;\n"
    "            padding:12px 0; border-bottom:1px dashed #E5E6EB;\n"
    "        }\n"
    "        .path-item:last-child { border-bottom:none; }\n"
    "        .station-marker {\n"
    "            width:12px; height:12px; background-color:#165DFF;\n"
    "            border-radius:50%%; margin-right:12px;\n"
    "        }\n"
    "        .transfer-tag {\n"
    "            color:#FF7D00; margin-left:12px; padding:2px 8px;\n"
    "            border-radius:12px; background-color:rgba(255,125,0,0.1); font-size:12px;\n"
    "        }\n"
    "        .ai-content {\n"
    "            white-space:pre-wrap; padding:16px; border-radius:8px;\n"
    "            border:1px solid #E5E6EB; line-height:1.8;\n"
    "        }\n"
    "        .error {\n"
    "            color:#F53F3F; padding:16px;\n"
    "            background-color:rgba(245,63,63,0.1); border-radius:8px;\n"
    "            border:1px solid rgba(245,63,63,0.2);\n"
    "        }\n"
    "        .hidden { display:none; }\n"
    "        @keyframes spin {\n"
    "            0%% { transform: rotate(0deg); }\n"
    "            100%% { transform: rotate(360deg); }\n"
    "        }\n"
    "        @media (max-width:768px) {\n"
    "            .container { margin:0 16px; }\n"
    "            .content { padding:16px; }\n"
    "            .menu-item { padding:14px 12px; font-size:14px; }\n"
    "        }\n";

/* ========== 主函数 ========== */

int main() {
    printf("Content-type: text/html; charset=UTF-8\n\n");

    // 解析CGI查询参数
    char* query = getenv("QUERY_STRING");
    char station[100] = "";
    if (query && strlen(query) > 0) {
        char* stationPtr = strstr(query, "station=");
        if (stationPtr) {
            stationPtr += 8;
            char* amp = strstr(stationPtr, "&");
            if (amp) *amp = '\0';
            urlDecode(station, stationPtr);
        }
    }

    // 转义用户输入以防XSS
    char escStation[200];
    escapeHtml(escStation, station, sizeof(escStation));

    // 输出HTML页面
    printf("<!DOCTYPE html>\n");
    printf("<html lang=\"zh-CN\">\n");
    printf("<head>\n");
    printf("    <meta charset=\"UTF-8\">\n");
    printf("    <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n");
    printf("    <title>地铁AI攻略查询</title>\n");
    printf("    <style>\n");
    printf("%s", HTML_STYLE);
    printf("    </style>\n");
    printf("</head>\n");
    printf("<body>\n");
    printf("    <div class=\"container\">\n");
    printf("        <div class=\"header\">\n");
    printf("            <h1>地铁功能查询</h1>\n");
    printf("        </div>\n");
    printf("        <div class=\"menu\">\n");
    printf("            <div class=\"menu-item\" onclick=\"window.location.href='/subway.html'\">返回首页</div>\n");
    printf("            <div class=\"menu-item\""
           " onclick=\"window.location.href='/cgi-bin/subway_shortest_path.cgi'\">最短路径查询</div>\n");
    printf("            <div class=\"menu-item active\""
           " onclick=\"window.location.href='/cgi-bin/subway_ai_strategy.cgi'\">AI攻略查询</div>\n");
    printf("        </div>\n");
    printf("        <div class=\"content\">\n");
    printf("            <div id=\"ai-strategy-form\">\n");
    printf("                <form action=\"/cgi-bin/subway_ai_strategy.cgi\" method=\"get\">\n");
    printf("                    <div class=\"form-group\">\n");
    printf("                        <label for=\"station\">地铁站:</label>\n");
    printf("                        <input type=\"text\" id=\"station\" name=\"station\""
           " value=\"%s\" required placeholder=\"请输入地铁站名称\">\n", escStation);
    printf("                    </div>\n");
    printf("                    <button type=\"submit\" class=\"btn\">获取AI攻略</button>\n");
    printf("                </form>\n");
    printf("            </div>\n");
    printf("            <div id=\"result\">\n");

    // 若用户输入了站点名称，调用AI攻略接口
    if (strlen(station) > 0) {
        char* access_token = get_access_token();
        get_ai_strategy(station, access_token);
        if (access_token) free(access_token);
    }

    printf("            </div>\n");
    printf("        </div>\n");
    printf("    </div>\n");
    printf("</body>\n");
    printf("</html>\n");

    return 0;
}
