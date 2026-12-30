/****************************************************************************
    lotr_xml.c
    Minimal zero-dependency XML DOM & parser replacing libxml2 for nxdk

    Produces plain, indented ASCII XML readable by desktop libxml2, and
    parses standard libxml2-generated LOTR savegames (uncompressed).
*****************************************************************************/
#include "lotr_xml.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static xmlChar *
xstrdup_n(const char *s, size_t n)
{
    xmlChar *out = (xmlChar *)malloc(n + 1);
    if (!out)
        return NULL;
    if (n > 0 && s)
        memcpy(out, s, n);
    out[n] = '\0';
    return out;
}

static xmlChar *
xstrdup(const char *s)
{
    if (!s)
        return NULL;
    return xstrdup_n(s, strlen(s));
}

int
xmlStrcmp(const xmlChar *str1, const xmlChar *str2)
{
    if (str1 == str2)
        return 0;
    if (!str1)
        return -1;
    if (!str2)
        return 1;
    return strcmp((const char *)str1, (const char *)str2);
}

int
xmlStrlen(const xmlChar *str)
{
    if (!str)
        return 0;
    return (int)strlen((const char *)str);
}

xmlDocPtr
xmlNewDoc(const xmlChar *version)
{
    xmlDocPtr doc = (xmlDocPtr)calloc(1, sizeof(xmlDoc));
    if (!doc)
        return NULL;
    doc->version = xstrdup(version ? (const char *)version : "1.0");
    doc->compression = 0;
    doc->root = NULL;
    return doc;
}

void
xmlSetDocCompressMode(xmlDocPtr doc, int mode)
{
    /* Write uncompressed plain ASCII XML so zero zlib dependency is required */
    if (doc)
        doc->compression = 0;
    (void)mode;
}

void
xmlDocSetRootElement(xmlDocPtr doc, xmlNodePtr root)
{
    if (doc)
        doc->root = root;
}

xmlNodePtr
xmlDocGetRootElement(xmlDocPtr doc)
{
    return doc ? doc->root : NULL;
}

xmlNodePtr
xmlNewNode(void *ns, const xmlChar *name)
{
    xmlNodePtr node;
    (void)ns;
    node = (xmlNodePtr)calloc(1, sizeof(xmlNode));
    if (!node)
        return NULL;
    node->type = XML_ELEMENT_NODE;
    node->name = xstrdup((const char *)name);
    return node;
}

xmlNodePtr
xmlAddChild(xmlNodePtr parent, xmlNodePtr cur)
{
    xmlNodePtr tail;
    if (!parent || !cur)
        return cur;
    cur->parent = parent;
    cur->next = NULL;
    if (!parent->xmlChildrenNode) {
        parent->xmlChildrenNode = cur;
        return cur;
    }
    tail = parent->xmlChildrenNode;
    while (tail->next)
        tail = tail->next;
    tail->next = cur;
    return cur;
}

xmlNodePtr
xmlNewTextChild(xmlNodePtr parent, void *ns, const xmlChar *name,
                const xmlChar *content)
{
    xmlNodePtr node;
    xmlNodePtr text_node;
    (void)ns;
    node = xmlNewNode(NULL, name);
    if (!node)
        return NULL;
    text_node = (xmlNodePtr)calloc(1, sizeof(xmlNode));
    if (text_node) {
        text_node->type = XML_TEXT_NODE;
        text_node->name = xstrdup("text");
        text_node->content = xstrdup(content ? (const char *)content : "");
        xmlAddChild(node, text_node);
    }
    node->content = xstrdup(content ? (const char *)content : "");
    if (parent)
        xmlAddChild(parent, node);
    return node;
}

int
xmlNodeIsText(const xmlNodePtr node)
{
    return (node != NULL && node->type == XML_TEXT_NODE);
}

xmlChar *
xmlNodeGetContent(const xmlNodePtr cur)
{
    xmlNodePtr child;
    if (!cur)
        return NULL;
    if (cur->content)
        return xstrdup((const char *)cur->content);
    for (child = cur->xmlChildrenNode; child != NULL; child = child->next) {
        if (child->type == XML_TEXT_NODE && child->content)
            return xstrdup((const char *)child->content);
    }
    return xstrdup("");
}

void
xmlFree(void *ptr)
{
    free(ptr);
}

static void
free_node_recursive(xmlNodePtr node)
{
    while (node) {
        xmlNodePtr next = node->next;
        if (node->xmlChildrenNode)
            free_node_recursive(node->xmlChildrenNode);
        free(node->name);
        free(node->content);
        free(node);
        node = next;
    }
}

void
xmlFreeDoc(xmlDocPtr doc)
{
    if (!doc)
        return;
    free_node_recursive(doc->root);
    free(doc->version);
    free(doc);
}

/* ---------- Serialization ---------- */

static void
write_escaped(FILE *fp, const xmlChar *s)
{
    if (!s)
        return;
    for (; *s; ++s) {
        switch (*s) {
            case '&':
                fputs("&amp;", fp);
                break;
            case '<':
                fputs("&lt;", fp);
                break;
            case '>':
                fputs("&gt;", fp);
                break;
            case '"':
                fputs("&quot;", fp);
                break;
            default:
                fputc(*s, fp);
                break;
        }
    }
}

static int
has_element_children(xmlNodePtr node)
{
    xmlNodePtr c;
    for (c = node->xmlChildrenNode; c; c = c->next) {
        if (c->type == XML_ELEMENT_NODE)
            return 1;
    }
    return 0;
}

static void
write_indent(FILE *fp, int depth)
{
    int i;
    for (i = 0; i < depth; ++i)
        fputs("  ", fp);
}

static void
write_node(FILE *fp, xmlNodePtr node, int depth, int format)
{
    if (!node || node->type != XML_ELEMENT_NODE)
        return;

    if (format)
        write_indent(fp, depth);

    fprintf(fp, "<%s", node->name ? (const char *)node->name : "");

    if (!node->xmlChildrenNode && (!node->content || node->content[0] == '\0')) {
        fputs("/>", fp);
        if (format)
            fputc('\n', fp);
        return;
    }

    fputc('>', fp);

    if (has_element_children(node)) {
        xmlNodePtr child;
        if (format)
            fputc('\n', fp);
        for (child = node->xmlChildrenNode; child; child = child->next) {
            if (child->type == XML_ELEMENT_NODE)
                write_node(fp, child, depth + 1, format);
        }
        if (format)
            write_indent(fp, depth);
        fprintf(fp, "</%s>", node->name ? (const char *)node->name : "");
        if (format)
            fputc('\n', fp);
    } else {
        const xmlChar *txt = node->content;
        if (!txt && node->xmlChildrenNode &&
            node->xmlChildrenNode->type == XML_TEXT_NODE)
            txt = node->xmlChildrenNode->content;
        write_escaped(fp, txt);
        fprintf(fp, "</%s>", node->name ? (const char *)node->name : "");
        if (format)
            fputc('\n', fp);
    }
}

int
xmlSaveFormatFileEnc(const char *filename, xmlDocPtr doc,
                     const char *encoding, int format)
{
    FILE *fp;
    if (!filename || !doc || !doc->root)
        return -1;
    fp = fopen(filename, "wb");
    if (!fp)
        return -1;
    fprintf(fp, "<?xml version=\"%s\" encoding=\"%s\"?>\n",
            doc->version ? (const char *)doc->version : "1.0",
            encoding ? encoding : "ascii");
    write_node(fp, doc->root, 0, format);
    if (fflush(fp) != 0 || ferror(fp) != 0) {
        fclose(fp);
        return -1;
    }
    if (fclose(fp) != 0)
        return -1;
    return 0;
}

/* ---------- Recursive-descent parser ---------- */

typedef struct {
    const char *buf;
    size_t len;
    size_t pos;
} XmlParser;

static void
skip_ws(XmlParser *p)
{
    while (p->pos < p->len && isspace((unsigned char)p->buf[p->pos]))
        p->pos++;
}

static xmlChar *
decode_entities_n(const char *src, size_t len)
{
    char *out = (char *)malloc(len + 1);
    size_t i = 0, o = 0;
    if (!out)
        return NULL;
    while (i < len) {
        if (src[i] == '&') {
            if (i + 4 <= len && memcmp(src + i, "&lt;", 4) == 0) {
                out[o++] = '<';
                i += 4;
            } else if (i + 4 <= len && memcmp(src + i, "&gt;", 4) == 0) {
                out[o++] = '>';
                i += 4;
            } else if (i + 5 <= len && memcmp(src + i, "&amp;", 5) == 0) {
                out[o++] = '&';
                i += 5;
            } else if (i + 6 <= len && memcmp(src + i, "&quot;", 6) == 0) {
                out[o++] = '"';
                i += 6;
            } else if (i + 6 <= len && memcmp(src + i, "&apos;", 6) == 0) {
                out[o++] = '\'';
                i += 6;
            } else {
                out[o++] = src[i++];
            }
        } else {
            out[o++] = src[i++];
        }
    }
    out[o] = '\0';
    return (xmlChar *)out;
}

static int
is_name_char(unsigned char c)
{
    return isalnum(c) || c == '_' || c == '-' || c == ':' || c == '.';
}

static int
skip_pi_or_comment(XmlParser *p)
{
    if (p->pos + 1 < p->len && p->buf[p->pos] == '<' && p->buf[p->pos + 1] == '?') {
        const char *end = strstr(p->buf + p->pos + 2, "?>");
        if (!end)
            return -1;
        p->pos = (size_t)(end - p->buf) + 2;
        return 1;
    }
    if (p->pos + 3 < p->len && memcmp(p->buf + p->pos, "<!--", 4) == 0) {
        const char *end = strstr(p->buf + p->pos + 4, "-->");
        if (!end)
            return -1;
        p->pos = (size_t)(end - p->buf) + 3;
        return 1;
    }
    return 0;
}

static xmlNodePtr
parse_element(XmlParser *p)
{
    size_t name_start, name_len;
    xmlChar *tag_name;
    xmlNodePtr node;
    int self_closing = 0;

    skip_ws(p);
    while (p->pos < p->len) {
        int skipped = skip_pi_or_comment(p);
        if (skipped < 0)
            return NULL;
        if (skipped == 0)
            break;
        skip_ws(p);
    }

    if (p->pos >= p->len || p->buf[p->pos] != '<')
        return NULL;
    p->pos++; /* consume '<' */

    if (p->pos >= p->len || p->buf[p->pos] == '/')
        return NULL;

    name_start = p->pos;
    while (p->pos < p->len && is_name_char((unsigned char)p->buf[p->pos]))
        p->pos++;
    name_len = p->pos - name_start;
    if (name_len == 0)
        return NULL;

    tag_name = xstrdup_n(p->buf + name_start, name_len);
    node = xmlNewNode(NULL, tag_name);
    free(tag_name);
    if (!node)
        return NULL;

    /* Skip any attributes until '>' or '/>' */
    while (p->pos < p->len) {
        char c = p->buf[p->pos];
        if (c == '"' || c == '\'') {
            char quote = c;
            p->pos++;
            while (p->pos < p->len && p->buf[p->pos] != quote)
                p->pos++;
            if (p->pos < p->len)
                p->pos++;
            continue;
        }
        if (c == '/' && p->pos + 1 < p->len && p->buf[p->pos + 1] == '>') {
            self_closing = 1;
            p->pos += 2;
            break;
        }
        if (c == '>') {
            p->pos++;
            break;
        }
        p->pos++;
    }

    if (self_closing)
        return node;

    /* Parse child nodes and text content */
    while (p->pos < p->len) {
        size_t text_start = p->pos;
        size_t text_len;
        int only_ws = 1;
        size_t k;

        while (p->pos < p->len && p->buf[p->pos] != '<')
            p->pos++;
        text_len = p->pos - text_start;

        for (k = 0; k < text_len; ++k) {
            if (!isspace((unsigned char)p->buf[text_start + k])) {
                only_ws = 0;
                break;
            }
        }

        if (!only_ws && text_len > 0) {
            xmlChar *decoded = decode_entities_n(p->buf + text_start, text_len);
            if (decoded) {
                free(node->content);
                node->content = decoded;
            }
        }

        if (p->pos >= p->len)
            break;

        if (p->pos + 1 < p->len && p->buf[p->pos + 1] == '/') {
            /* Closing tag */
            p->pos += 2;
            while (p->pos < p->len && p->buf[p->pos] != '>')
                p->pos++;
            if (p->pos < p->len)
                p->pos++;
            return node;
        }

        if (skip_pi_or_comment(p) > 0)
            continue;

        {
            xmlNodePtr child = parse_element(p);
            if (!child)
                break;
            xmlAddChild(node, child);
        }
    }

    return node;
}

xmlDocPtr
xmlParseFile(const char *filename)
{
    FILE *fp;
    long sz;
    char *buf;
    size_t read_bytes;
    XmlParser parser;
    xmlDocPtr doc;
    xmlNodePtr root;

    if (!filename)
        return NULL;

    fp = fopen(filename, "rb");
    if (!fp)
        return NULL;

    fseek(fp, 0, SEEK_END);
    sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);

    if (sz <= 0 || sz > 4 * 1024 * 1024) {
        fclose(fp);
        return NULL;
    }

    buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }

    read_bytes = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[read_bytes] = '\0';

    /* Reject gzip-compressed XML (libxml2 savegame magic 0x1F 0x8B) gracefully */
    if (read_bytes >= 2 &&
        (unsigned char)buf[0] == 0x1f &&
        (unsigned char)buf[1] == 0x8b) {
        fprintf(stderr, "lotr_xml: compressed savegame not supported; decompress first: %s\n",
                filename);
        free(buf);
        return NULL;
    }

    parser.buf = buf;
    parser.len = read_bytes;
    parser.pos = 0;

    root = parse_element(&parser);
    free(buf);

    if (!root)
        return NULL;

    doc = xmlNewDoc((const xmlChar *)"1.0");
    if (!doc) {
        free_node_recursive(root);
        return NULL;
    }
    doc->root = root;
    return doc;
}
