/**
 * 深圳地铁最短路径查询 (CGI程序)
 * 基于Dijkstra算法计算两站点之间的最短路径
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <ctype.h>

#define MAX_STATIONS 1000
#define MAX_NAME_LENGTH 50
#define INF INT_MAX

/* ========== 数据结构定义 ========== */

typedef struct EdgeNode {
    int adjVex;             // 邻接站点ID
    int weight;             // 边权重（两站之间耗时，固定2分钟）
    int line;               // 所属线路
    struct EdgeNode* next;  // 下一个边节点
} EdgeNode;

typedef struct AdjList {
    EdgeNode* firstEdge;    // 边链表头指针
} AdjList;

typedef struct Station {
    char name[MAX_NAME_LENGTH];
    int id;
    int line;
} Station;

typedef struct Graph {
    AdjList adjList[MAX_STATIONS];
    Station stations[MAX_STATIONS];
    int stationCount;
    int stationMap[MAX_STATIONS];
} Graph;

typedef struct {
    int dist;   // 最短距离
    int prev;   // 前驱站点ID
    int line;   // 到达该站点的线路（用于计算换乘）
} DijkstraInfo;

/* ========== 函数声明 ========== */

Graph* createGraph();
int addStation(Graph* graph, const char* name, int line);
void addEdge(Graph* graph, int src, int dest, int line);
Graph* loadMetroFromCSV(Graph* graph, const char* filename);
void dijkstra(Graph* graph, int start, DijkstraInfo* info);
void getPath(Graph* graph, DijkstraInfo* info, int start, int end);
int findStationId(Graph* graph, const char* name);
void freeGraph(Graph* graph);
void trimString(char* str);
void urlDecode(char* dest, const char* src);
void escapeHtml(char* dest, const char* src, size_t destSize);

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

/* ========== 图操作 ========== */

Graph* createGraph() {
    Graph* graph = (Graph*)malloc(sizeof(Graph));
    if (!graph) {
        fprintf(stderr, "内存分配失败\n");
        exit(EXIT_FAILURE);
    }
    graph->stationCount = 0;
    for (int i = 0; i < MAX_STATIONS; i++) {
        graph->adjList[i].firstEdge = NULL;
        graph->stationMap[i] = -1;
    }
    return graph;
}

int addStation(Graph* graph, const char* name, int line) {
    for (int i = 0; i < graph->stationCount; i++) {
        if (strcmp(graph->stations[i].name, name) == 0)
            return i;  // 站点已存在，返回现有ID
    }
    if (graph->stationCount >= MAX_STATIONS) {
        fprintf(stderr, "站点数量已达到上限\n");
        return -1;
    }
    Station* s = &graph->stations[graph->stationCount];
    strcpy(s->name, name);
    s->id = graph->stationCount;
    s->line = line;
    graph->stationMap[graph->stationCount] = graph->stationCount;
    return graph->stationCount++;
}

void addEdge(Graph* graph, int src, int dest, int line) {
    // src -> dest
    EdgeNode* node = (EdgeNode*)malloc(sizeof(EdgeNode));
    node->adjVex = dest;
    node->weight = 2;
    node->line = line;
    node->next = graph->adjList[src].firstEdge;
    graph->adjList[src].firstEdge = node;

    // dest -> src (地铁双向通行)
    node = (EdgeNode*)malloc(sizeof(EdgeNode));
    node->adjVex = src;
    node->weight = 2;
    node->line = line;
    node->next = graph->adjList[dest].firstEdge;
    graph->adjList[dest].firstEdge = node;
}

Graph* loadMetroFromCSV(Graph* graph, const char* filename) {
    FILE* file = fopen(filename, "r");
    if (!file) {
        perror("无法打开CSV文件");
        exit(EXIT_FAILURE);
    }
    char line[256];
    fgets(line, sizeof(line), file);  // 跳过表头

    int prevLine = -1, prevId = -1;
    while (fgets(line, sizeof(line), file)) {
        char lineName[50], stationName[50];
        int seq;
        if (sscanf(line, "%[^,],%d,%[^\n]", lineName, &seq, stationName) != 3)
            continue;
        int lineNum = atoi(lineName);
        int stationId = addStation(graph, stationName, lineNum);
        if (stationId == -1) continue;

        if (prevId != -1 && prevLine == lineNum)
            addEdge(graph, prevId, stationId, lineNum);
        prevId = stationId;
        prevLine = lineNum;
    }
    fclose(file);
    return graph;
}

/* ========== Dijkstra最短路径算法 ========== */

void dijkstra(Graph* graph, int start, DijkstraInfo* info) {
    int visited[MAX_STATIONS] = {0};

    for (int i = 0; i < graph->stationCount; i++) {
        info[i].dist = INF;
        info[i].prev = -1;
        info[i].line = -1;
        visited[i] = 0;
    }
    info[start].dist = 0;

    for (int i = 0; i < graph->stationCount; i++) {
        int minDist = INF, u = -1;
        for (int j = 0; j < graph->stationCount; j++) {
            if (!visited[j] && info[j].dist < minDist) {
                minDist = info[j].dist;
                u = j;
            }
        }
        if (u == -1) break;
        visited[u] = 1;

        EdgeNode* p = graph->adjList[u].firstEdge;
        while (p) {
            int v = p->adjVex;
            if (!visited[v] && info[u].dist != INF &&
                info[u].dist + p->weight < info[v].dist) {
                info[v].dist = info[u].dist + p->weight;
                info[v].prev = u;
                info[v].line = p->line;
            }
            p = p->next;
        }
    }
}

void getPath(Graph* graph, DijkstraInfo* info, int start, int end) {
    if (info[end].prev == -1 && start != end) {
        printf("<p class=\"error\">无有效路径，请检查站点名称</p>\n");
        return;
    }

    // 反向回溯路径
    int pathArr[MAX_STATIONS], idx = 0;
    for (int u = end; u != -1; u = info[u].prev)
        pathArr[idx++] = u;

    // 反转为起点→终点顺序
    for (int i = 0; i < idx / 2; i++) {
        int temp = pathArr[i];
        pathArr[i] = pathArr[idx - 1 - i];
        pathArr[idx - 1 - i] = temp;
    }

    // 计算换乘次数
    int transfers = 0, prevLine = -1;
    for (int i = 1; i < idx; i++) {
        int currentLine = info[pathArr[i]].line;
        if (i == 1)
            prevLine = currentLine;
        else if (currentLine != prevLine) {
            transfers++;
            prevLine = currentLine;
        }
    }

    // 输出HTML结果
    printf("<div class=\"result-content\">\n");
    printf("<h3>推荐路线</h3>\n");
    printf("<p class=\"mb-2\"><strong>总站点数：</strong>%d站 | "
           "<strong>换乘次数：</strong>%d次 | "
           "<strong>预计时间：</strong>%d分钟</p>\n",
           idx - 1, transfers, info[end].dist);
    printf("<ul class=\"path-list\">\n");
    for (int i = 0; i < idx; i++) {
        printf("  <li class=\"path-item\">\n");
        printf("    <span class=\"station-marker\"></span>\n");
        printf("    <span>%s</span>\n", graph->stations[pathArr[i]].name);
        if (i > 1 && info[pathArr[i]].line != info[pathArr[i-1]].line)
            printf("    <span class=\"transfer-tag\">[换乘]</span>\n");
        printf("  </li>\n");
    }
    printf("</ul>\n");
    printf("</div>\n");
}

int findStationId(Graph* graph, const char* name) {
    for (int i = 0; i < graph->stationCount; i++) {
        if (strcmp(graph->stations[i].name, name) == 0)
            return i;
    }
    return -1;
}

void freeGraph(Graph* graph) {
    if (!graph) return;
    for (int i = 0; i < graph->stationCount; i++) {
        EdgeNode* p = graph->adjList[i].firstEdge;
        while (p) {
            EdgeNode* temp = p;
            p = p->next;
            free(temp);
        }
    }
    free(graph);
}

/* ========== HTML模板 (内嵌CSS) ========== */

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
    char start[100] = "", end[100] = "";
    if (query && strlen(query) > 0) {
        char* startPtr = strstr(query, "start=");
        char* endPtr = strstr(query, "&end=");
        if (startPtr && endPtr) {
            startPtr += 6;
            char* amp = strstr(startPtr, "&");
            if (amp) *amp = '\0';
            urlDecode(start, startPtr);
            endPtr += 5;
            char* amp2 = strstr(endPtr, "&");
            if (amp2) *amp2 = '\0';
            urlDecode(end, endPtr);
        }
    }

    // 转义用户输入以防XSS
    char escStart[200], escEnd[200];
    escapeHtml(escStart, start, sizeof(escStart));
    escapeHtml(escEnd, end, sizeof(escEnd));

    // 输出HTML页面
    printf("<!DOCTYPE html>\n");
    printf("<html lang=\"zh-CN\">\n");
    printf("<head>\n");
    printf("    <meta charset=\"UTF-8\">\n");
    printf("    <meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n");
    printf("    <title>地铁最短路径查询</title>\n");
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
    printf("            <div class=\"menu-item active\""
           " onclick=\"window.location.href='/cgi-bin/subway_shortest_path.cgi'\">最短路径查询</div>\n");
    printf("            <div class=\"menu-item\""
           " onclick=\"window.location.href='/cgi-bin/subway_ai_strategy.cgi'\">AI攻略查询</div>\n");
    printf("        </div>\n");
    printf("        <div class=\"content\">\n");
    printf("            <div id=\"shortest-path-form\">\n");
    printf("                <form action=\"/cgi-bin/subway_shortest_path.cgi\" method=\"get\">\n");
    printf("                    <div class=\"form-group\">\n");
    printf("                        <label for=\"start\">起点站:</label>\n");
    printf("                        <input type=\"text\" id=\"start\" name=\"start\""
           " value=\"%s\" required placeholder=\"请输入起点站名称\">\n", escStart);
    printf("                    </div>\n");
    printf("                    <div class=\"form-group\">\n");
    printf("                        <label for=\"end\">终点站:</label>\n");
    printf("                        <input type=\"text\" id=\"end\" name=\"end\""
           " value=\"%s\" required placeholder=\"请输入终点站名称\">\n", escEnd);
    printf("                    </div>\n");
    printf("                    <button type=\"submit\" class=\"btn\">查询最短路径</button>\n");
    printf("                </form>\n");
    printf("            </div>\n");
    printf("            <div id=\"result\">\n");

    // 若有输入则执行查询
    if (strlen(start) > 0 && strlen(end) > 0) {
        Graph* graph = createGraph();
        loadMetroFromCSV(graph, "shenzhen_subway.csv");

        int start_idx = findStationId(graph, start);
        int end_idx = findStationId(graph, end);

        if (start_idx == -1 || end_idx == -1) {
            printf("<p class=\"error\">未找到站点，请检查名称是否正确</p>\n");
        } else {
            DijkstraInfo info[MAX_STATIONS];
            dijkstra(graph, start_idx, info);
            getPath(graph, info, start_idx, end_idx);
        }
        freeGraph(graph);
    }

    printf("            </div>\n");
    printf("        </div>\n");
    printf("    </div>\n");
    printf("</body>\n");
    printf("</html>\n");
    return 0;
}
