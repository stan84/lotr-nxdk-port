/****************************************************************************
    lotr_xml.h
    Minimal zero-dependency XML DOM shim replacing libxml2 for nxdk (Xbox)

    Supports the exact subset of libxml2 used by LOTR engine:
    savegame serialization (ASCII XML) and deserialization compatible
    with desktop libxml2 savegames.
*****************************************************************************/
#ifndef _LOTR_XML_H
#define _LOTR_XML_H

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned char xmlChar;

typedef enum {
    XML_ELEMENT_NODE = 1,
    XML_TEXT_NODE = 3
} xmlElementType;

typedef struct _xmlNode xmlNode;
typedef xmlNode *xmlNodePtr;

struct _xmlNode {
    xmlElementType type;
    xmlChar *name;
    xmlChar *content;
    xmlNodePtr parent;
    xmlNodePtr xmlChildrenNode;
    xmlNodePtr next;
};

typedef struct _xmlDoc {
    xmlChar *version;
    int compression;
    xmlNodePtr root;
} xmlDoc;

typedef xmlDoc *xmlDocPtr;

/* Document lifecycle */
extern xmlDocPtr xmlNewDoc(const xmlChar *version);
extern void xmlSetDocCompressMode(xmlDocPtr doc, int mode);
extern void xmlDocSetRootElement(xmlDocPtr doc, xmlNodePtr root);
extern xmlNodePtr xmlDocGetRootElement(xmlDocPtr doc);
extern void xmlFreeDoc(xmlDocPtr doc);

/* Node creation & traversal */
extern xmlNodePtr xmlNewNode(void *ns, const xmlChar *name);
extern xmlNodePtr xmlAddChild(xmlNodePtr parent, xmlNodePtr cur);
extern xmlNodePtr xmlNewTextChild(xmlNodePtr parent, void *ns,
                                  const xmlChar *name,
                                  const xmlChar *content);
extern int xmlNodeIsText(const xmlNodePtr node);
extern xmlChar *xmlNodeGetContent(const xmlNodePtr cur);
extern void xmlFree(void *ptr);

/* String helpers */
extern int xmlStrcmp(const xmlChar *str1, const xmlChar *str2);
extern int xmlStrlen(const xmlChar *str);

/* File I/O */
extern int xmlSaveFormatFileEnc(const char *filename, xmlDocPtr doc,
                                const char *encoding, int format);
extern xmlDocPtr xmlParseFile(const char *filename);

#ifdef __cplusplus
}
#endif

#endif /* _LOTR_XML_H */
