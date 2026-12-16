-- SPDX-License-Identifier: GPL-3.0-only
-- Pandoc filter of the manual (manual.yaml). The chapters link each other as files (`04-keys.md`, `04-keys.md#x`),
-- which GitHub and Hugo follow. In the one document Pandoc makes from them (file-scope: true, so the same heading in
-- two chapters stays two headings), `04-keys.md#x` becomes `#keys.md__x` already (an identifier starts with a letter,
-- so Pandoc drops the `04-`); this filter turns the link to a chapter file as a whole (`#keys.md`) into a link to the
-- chapter's first heading. A link to a file that is not a chapter keeps its target.
-- The index (00-index.md, `index.md` here) is plain Markdown for GitHub and Hugo: its headings get no number here, and
-- its Contents heading and the list after it are left out, since Pandoc's table of contents lists the chapters.
local INDEX = "index.md"
local APPENDICES = { ["synthesis-basics.md"] = true, ["credits.md"] = true }
local first = {}

local function chapter_of(id)
  return id:match("^(.-%.md)__")
end

local function index_blocks(blocks)
  local out = pandoc.Blocks({})
  local i = 1
  while i <= #blocks do
    local b = blocks[i]
    if b.t == "Header" and b.identifier == INDEX .. "__contents" then
      if blocks[i + 1] and blocks[i + 1].t == "OrderedList" then i = i + 1 end
    else
      if b.t == "Header" and chapter_of(b.identifier) == INDEX then
        b.classes:insert("unnumbered")
        if b.level > 1 then b.classes:insert("unlisted") end
      end
      out:insert(b)
    end
    i = i + 1
  end
  return out
end

-- The appendices (synthesis basics, credits) print after the chapters with no number, their sub-headings too.
local function appendix_headings(blocks)
  return blocks:walk({
    Header = function(h)
      if APPENDICES[chapter_of(h.identifier) or ""] then
        h.classes:insert("unnumbered")
        return h
      end
    end,
  })
end

function Pandoc(doc)
  doc.blocks = appendix_headings(index_blocks(doc.blocks))
  doc.blocks:walk({
    Header = function(h)
      local file = chapter_of(h.identifier)
      if file and not first[file] then first[file] = h.identifier end
    end,
  })
  return doc:walk({
    Link = function(l)
      local file = l.target:match("^#(.-%.md)$")
      if file then
        if first[file] then
          l.target = "#" .. first[file]
        else
          l.target = file
        end
        return l
      end
    end,
  })
end
