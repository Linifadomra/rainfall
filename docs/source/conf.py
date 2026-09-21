import os
import sys


sys.path.insert(0, os.path.abspath("../.."))

project = 'Rainfall'
copyright = '2026, Linifadomra'
author = 'Linifadomra'
release = '0.5.0'

extensions = [
    "breathe",
    "exhale",
]

templates_path = ['_templates']
exclude_patterns = []

breathe_projects = {
    "Rainfall": os.path.abspath("../xml")
}
breathe_default_project = "Rainfall"

breathe_default_members = ("members", "undoc-members")

html_theme = "sphinx_rtd_theme"
html_static_path = ['_static']

primary_domain = 'cpp'
highlight_language = 'cpp'

exhale_args = {
    "containmentFolder": "./api",

    "rootFileName": "library_root.rst",
    "rootFileTitle": "API Reference",

    "doxygenStripFromPath": "../../",

    "exhaleExecutesDoxygen": True,
    "exhaleDoxygenStdin": """
        INPUT = ../../include
        RECURSIVE = YES
        GENERATE_XML = YES
    """,
}