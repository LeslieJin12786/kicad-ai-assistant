# The native AI assistant calls this backend through its Python CLI.
install( DIRECTORY kicad_mcp
    DESTINATION ${KICAD_DATA}/calcbook
    PATTERN "__pycache__" EXCLUDE
    PATTERN "*.pyc" EXCLUDE
    )

install( FILES requirements.txt README.md LICENSE
    DESTINATION ${KICAD_DATA}/calcbook
    )
