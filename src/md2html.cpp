
#include "pch.h"
#include <algorithm>
#include "md2html.h"

////////////////////////////////////////////////////////////////////////////////

static const char PREFIX[] = u8R"HTML(<!DOCTYPE html>
<html>
<head>
<meta http-equiv="X-UA-Compatible" content="IE=edge">
<meta charset="utf-8">
<style>
body {
  box-sizing: border-box;
  max-width: 980px;
  margin: 0 auto;
  padding: 45px;
  color: #1f2328;
  background: #ffffff;
  font: 16px/1.5 "Segoe UI", Arial, sans-serif;
  overflow-wrap: break-word;
}
@media (max-width: 767px) {
  body { padding: 15px; }
}
body > :first-child { margin-top: 0; }
body > :last-child { margin-bottom: 0; }
h1, h2, h3, h4, h5, h6 {
  margin: 1.5rem 0 1rem;
  font-weight: 600;
  line-height: 1.25;
}
h1, h2 {
  padding-bottom: .3em;
  border-bottom: 1px solid #d1d9e0;
}
h1 { font-size: 2em; }
h2 { font-size: 1.5em; }
h3 { font-size: 1.25em; }
h4 { font-size: 1em; }
h5 { font-size: .875em; }
h6 { font-size: .85em; color: #59636e; }
p, blockquote, ul, ol, table, pre {
  margin: 0 0 1rem;
}
a { color: #0969da; text-decoration: none; }
a:hover { text-decoration: underline; }
strong { font-weight: 600; }
blockquote {
  padding: 0 1em;
  color: #59636e;
  border: 1px solid #d1d9e0;
  border-left: .25em solid #d1d9e0;
}
blockquote > :first-child { margin-top: 0; }
blockquote > :last-child { margin-bottom: 0; }
ul, ol { padding-left: 2em; }
li + li { margin-top: .25em; }
li > p { margin-top: 1rem; }
li > ul, li > ol { margin-bottom: 0; }
code, pre {
  font-family: Consolas, monospace;
}
code {
  padding: .2em .4em;
  font-size: 85%;
  background: #f4f6f8;
  border-radius: 6px;
}
pre {
  padding: 1rem;
  overflow: auto;
  font-size: 85%;
  line-height: 1.45;
  background: #f4f6f8;
  border-radius: 6px;
}
pre code {
  padding: 0;
  font-size: 100%;
  white-space: pre;
  background: transparent;
  border-radius: 0;
}
table {
  display: block;
  width: max-content;
  max-width: 100%;
  overflow: auto;
  border-collapse: collapse;
}
th, td {
  padding: 6px 13px;
  border: 1px solid #d1d9e0;
}
th { font-weight: 600; }
tr:nth-child(even) { background: #f4f6f8; }
hr {
  height: .25em;
  margin: 1.5rem 0;
  border: 0;
  background: #d1d9e0;
}
img { max-width: 100%; }
li.task-list-item { list-style: none; }
input.task-list-item-checkbox { margin: 0 .5em .25em -1.6em; }
</style>
</head>
<body>
)HTML";

static const char SUFFIX[] = "</body>\n</html>\n";

////////////////////////////////////////////////////////////////////////////////

namespace {

    struct MemBuf
    {
        char* m_data = nullptr;
        MD_SIZE m_asize = 0;
        MD_SIZE m_size = 0;

        ////////////////////////////////////////////////////////////////////////

        explicit MemBuf(MD_SIZE new_asize = 0) :
            m_size(0),
            m_asize(new_asize),
            m_data(new_asize ? static_cast<char*>(malloc(new_asize)) : nullptr)
        {
        }

        ////////////////////////////////////////////////////////////////////////

        ~MemBuf()
        {
            if (m_data)
            {
                free(m_data);
            }
        }

        ////////////////////////////////////////////////////////////////////////

        void append(const char* data, MD_SIZE size)
        {
            // ignore possible overflow of m_size + size
            if (m_asize < m_size + size)
            {
                MD_SIZE new_asize = m_size + m_size / 2 + size;
                if (new_asize < m_size + size)
                {
                    new_asize = m_size + size;
                }
                m_data = static_cast<char*>(realloc(m_data, new_asize));
                m_asize = new_asize;
            }
            memcpy(m_data + m_size, data, size);
            m_size += size;
        }

        RoBuffer yield()
        {
            auto imax = static_cast<MD_SIZE>(INT_MAX);
            auto bounded = static_cast<int>(std::min(m_size, imax));
            RoBuffer res = {m_data, bounded};
            m_data = nullptr;
            m_size = m_asize = 0;
            return res;
        }
    };

    ////////////////////////////////////////////////////////////////////////////

    RoBuffer map_file(PCWSTR fname)
    {
        RoBuffer mf = {nullptr, 0};
        HANDLE file = CreateFile(
            fname,
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_SEQUENTIAL_SCAN,
            0
            );

        if (file == INVALID_HANDLE_VALUE)
        {
            return mf;
        }

        LARGE_INTEGER lsize;
        GetFileSizeEx(file, &lsize);
        ULONGLONG fsize = lsize.QuadPart;
        if (fsize > INT_MAX)
        {
            CloseHandle(file);
            return mf;
        }
        mf.size = static_cast<int>(fsize);

        HANDLE mapping = CreateFileMapping(
            file,
            nullptr,
            PAGE_READONLY,
            0,
            0,
            nullptr
            );
        CloseHandle(file);
        if (mapping == nullptr)
        {
            return mf;
        }

        mf.data = static_cast<const char*>(
            MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)
            );
        CloseHandle(mapping);
        return mf;
    }

    ////////////////////////////////////////////////////////////////////////////

    void process_output(const MD_CHAR* text, MD_SIZE size, void* userdata)
    {
        auto* buf = static_cast<MemBuf*>(userdata);
        buf->append(text, size);
    }
} // namespace

////////////////////////////////////////////////////////////////////////////////

RoBuffer md2html(PCWSTR file_name)
{
    const unsigned parser_flags = (
        MD_FLAG_PERMISSIVEATXHEADERS     |
        MD_FLAG_PERMISSIVEURLAUTOLINKS   |
        MD_FLAG_PERMISSIVEEMAILAUTOLINKS |
        MD_FLAG_TABLES                   |
        MD_FLAG_STRIKETHROUGH            |
        MD_FLAG_PERMISSIVEWWWAUTOLINKS   |
        MD_FLAG_TASKLISTS                |
        MD_FLAG_WIKILINKS                |
        MD_FLAG_SUPERSCRIPTS             |
        MD_FLAG_SUBSCRIPTS               |
        MD_FLAG_ADMONITIONS              |
        MD_FLAG_FOOTNOTES                |
        MD_FLAG_HIGHLIGHT
        );
    RoBuffer res = {nullptr, 0};

    auto mf = map_file(file_name);
    if (!mf.data)
    {
        return res;
    }

    auto plen = static_cast<MD_SIZE>(sizeof(PREFIX) - 1);
    MemBuf obuf(plen + (mf.size * 3) / 2);

    obuf.append(PREFIX, plen);
    md_html(
        mf.data,
        mf.size,
        process_output,
        &obuf,
        parser_flags,
        0
        );
    UnmapViewOfFile(mf.data);
    obuf.append(SUFFIX, static_cast<MD_SIZE>(sizeof(SUFFIX) - 1));
    return obuf.yield();
}

////////////////////////////////////////////////////////////////////////////////
