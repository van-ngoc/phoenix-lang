#include "phx_errors.h"

Diagnostic get_diagnostic(phx_error_t err) {
    switch(err) {
        case ERR_SYNTAX_ERROR:
            return (Diagnostic){ERR_SYNTAX_ERROR, "Syntaxe invalide.", "Avez-vous oublié un ';' ou une parenthèse ')' ?"};
        case ERR_UNDEFINED_VARIABLE:
            return (Diagnostic){ERR_UNDEFINED_VARIABLE, "Variable inconnue.", "Vérifiez que vous avez déclaré la variable avec 'let'."};
        default:
            return (Diagnostic){err, "Erreur inconnue.", "Consultez la documentation PHX-1.0."};
    }
}