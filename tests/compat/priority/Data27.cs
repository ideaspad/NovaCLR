// Generated from .NET 10.0.14 by tests/compat/priority/data_fields/generate.py.
using System.Data.Common;

public static class Data27Cases
{
    private static int Mix(int h, string name)
    {
        for (int i = 0; i < name.Length; ++i) h = unchecked(h * 31 + name[i]);
        return unchecked(h * 31 + name.Length);
    }

    public static int DbMetaDataCollectionNames0(int x)
    {
        int h = x;
        h = Mix(h, DbMetaDataCollectionNames.DataSourceInformation);
        h = Mix(h, DbMetaDataCollectionNames.DataTypes);
        h = Mix(h, DbMetaDataCollectionNames.MetaDataCollections);
        h = Mix(h, DbMetaDataCollectionNames.ReservedWords);
        h = Mix(h, DbMetaDataCollectionNames.Restrictions);
        return h;
    }

    public static int DbMetaDataColumnNames0(int x)
    {
        int h = x;
        h = Mix(h, DbMetaDataColumnNames.CollectionName);
        h = Mix(h, DbMetaDataColumnNames.ColumnSize);
        h = Mix(h, DbMetaDataColumnNames.CompositeIdentifierSeparatorPattern);
        h = Mix(h, DbMetaDataColumnNames.CreateFormat);
        h = Mix(h, DbMetaDataColumnNames.CreateParameters);
        h = Mix(h, DbMetaDataColumnNames.DataSourceProductName);
        h = Mix(h, DbMetaDataColumnNames.DataSourceProductVersion);
        h = Mix(h, DbMetaDataColumnNames.DataSourceProductVersionNormalized);
        return h;
    }

    public static int DbMetaDataColumnNames1(int x)
    {
        int h = x;
        h = Mix(h, DbMetaDataColumnNames.DataType);
        h = Mix(h, DbMetaDataColumnNames.GroupByBehavior);
        h = Mix(h, DbMetaDataColumnNames.IdentifierCase);
        h = Mix(h, DbMetaDataColumnNames.IdentifierPattern);
        h = Mix(h, DbMetaDataColumnNames.IsAutoIncrementable);
        h = Mix(h, DbMetaDataColumnNames.IsBestMatch);
        h = Mix(h, DbMetaDataColumnNames.IsCaseSensitive);
        h = Mix(h, DbMetaDataColumnNames.IsConcurrencyType);
        return h;
    }

    public static int DbMetaDataColumnNames2(int x)
    {
        int h = x;
        h = Mix(h, DbMetaDataColumnNames.IsFixedLength);
        h = Mix(h, DbMetaDataColumnNames.IsFixedPrecisionScale);
        h = Mix(h, DbMetaDataColumnNames.IsLiteralSupported);
        h = Mix(h, DbMetaDataColumnNames.IsLong);
        h = Mix(h, DbMetaDataColumnNames.IsNullable);
        h = Mix(h, DbMetaDataColumnNames.IsSearchable);
        h = Mix(h, DbMetaDataColumnNames.IsSearchableWithLike);
        h = Mix(h, DbMetaDataColumnNames.IsUnsigned);
        return h;
    }

    public static int DbMetaDataColumnNames3(int x)
    {
        int h = x;
        h = Mix(h, DbMetaDataColumnNames.LiteralPrefix);
        h = Mix(h, DbMetaDataColumnNames.LiteralSuffix);
        h = Mix(h, DbMetaDataColumnNames.MaximumScale);
        h = Mix(h, DbMetaDataColumnNames.MinimumScale);
        h = Mix(h, DbMetaDataColumnNames.NumberOfIdentifierParts);
        h = Mix(h, DbMetaDataColumnNames.NumberOfRestrictions);
        h = Mix(h, DbMetaDataColumnNames.OrderByColumnsInSelect);
        h = Mix(h, DbMetaDataColumnNames.ParameterMarkerFormat);
        return h;
    }

    public static int DbMetaDataColumnNames4(int x)
    {
        int h = x;
        h = Mix(h, DbMetaDataColumnNames.ParameterMarkerPattern);
        h = Mix(h, DbMetaDataColumnNames.ParameterNameMaxLength);
        h = Mix(h, DbMetaDataColumnNames.ParameterNamePattern);
        h = Mix(h, DbMetaDataColumnNames.ProviderDbType);
        h = Mix(h, DbMetaDataColumnNames.QuotedIdentifierCase);
        h = Mix(h, DbMetaDataColumnNames.QuotedIdentifierPattern);
        h = Mix(h, DbMetaDataColumnNames.ReservedWord);
        h = Mix(h, DbMetaDataColumnNames.StatementSeparatorPattern);
        return h;
    }

    public static int DbMetaDataColumnNames5(int x)
    {
        int h = x;
        h = Mix(h, DbMetaDataColumnNames.StringLiteralPattern);
        h = Mix(h, DbMetaDataColumnNames.SupportedJoinOperators);
        h = Mix(h, DbMetaDataColumnNames.TypeName);
        return h;
    }

    public static int SchemaTableColumn0(int x)
    {
        int h = x;
        h = Mix(h, SchemaTableColumn.AllowDBNull);
        h = Mix(h, SchemaTableColumn.BaseColumnName);
        h = Mix(h, SchemaTableColumn.BaseSchemaName);
        h = Mix(h, SchemaTableColumn.BaseTableName);
        h = Mix(h, SchemaTableColumn.ColumnName);
        h = Mix(h, SchemaTableColumn.ColumnOrdinal);
        h = Mix(h, SchemaTableColumn.ColumnSize);
        h = Mix(h, SchemaTableColumn.DataType);
        return h;
    }

    public static int SchemaTableColumn1(int x)
    {
        int h = x;
        h = Mix(h, SchemaTableColumn.IsAliased);
        h = Mix(h, SchemaTableColumn.IsExpression);
        h = Mix(h, SchemaTableColumn.IsKey);
        h = Mix(h, SchemaTableColumn.IsLong);
        h = Mix(h, SchemaTableColumn.IsUnique);
        h = Mix(h, SchemaTableColumn.NonVersionedProviderType);
        h = Mix(h, SchemaTableColumn.NumericPrecision);
        h = Mix(h, SchemaTableColumn.NumericScale);
        return h;
    }

    public static int SchemaTableColumn2(int x)
    {
        int h = x;
        h = Mix(h, SchemaTableColumn.ProviderType);
        return h;
    }

    public static int SchemaTableOptionalColumn0(int x)
    {
        int h = x;
        h = Mix(h, SchemaTableOptionalColumn.AutoIncrementSeed);
        h = Mix(h, SchemaTableOptionalColumn.AutoIncrementStep);
        h = Mix(h, SchemaTableOptionalColumn.BaseCatalogName);
        h = Mix(h, SchemaTableOptionalColumn.BaseColumnNamespace);
        h = Mix(h, SchemaTableOptionalColumn.BaseServerName);
        h = Mix(h, SchemaTableOptionalColumn.BaseTableNamespace);
        h = Mix(h, SchemaTableOptionalColumn.ColumnMapping);
        h = Mix(h, SchemaTableOptionalColumn.DefaultValue);
        return h;
    }

    public static int SchemaTableOptionalColumn1(int x)
    {
        int h = x;
        h = Mix(h, SchemaTableOptionalColumn.Expression);
        h = Mix(h, SchemaTableOptionalColumn.IsAutoIncrement);
        h = Mix(h, SchemaTableOptionalColumn.IsHidden);
        h = Mix(h, SchemaTableOptionalColumn.IsReadOnly);
        h = Mix(h, SchemaTableOptionalColumn.IsRowVersion);
        h = Mix(h, SchemaTableOptionalColumn.ProviderSpecificDataType);
        return h;
    }

    public static int RepeatedLoads(int x)
    {
        string a = SchemaTableColumn.ColumnName;
        string b = x < 0 ? SchemaTableColumn.ColumnName : "ColumnName";
        return object.ReferenceEquals(a, b) ? x : ~x;
    }
}
