-- SPDX-License-Identifier: GPL-3.0-only
-- Pandoc filter of the manual (manual.yaml). The chapters link each other as files (`04-keys.md`, `04-keys.md#x`),
-- which GitHub and Hugo follow. In the one document Pandoc makes from them (file-scope: true, so the same heading in
-- two chapters stays two headings), `04-keys.md#x` becomes `#04-keys.md__x` already; this filter turns the link to
-- a chapter file as a whole (`#04-keys.md`) into a link to the chapter's first heading. A link to a file that is
-- not a chapter keeps its target.
local first = {}

local function chapter_of(id)
  return id:match("^(.-%.md)__")
end

function Pandoc(doc)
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
